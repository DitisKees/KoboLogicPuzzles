#include "FtpClient.h"
#include "FtpPaths.h"
#include <Arduino.h>
#include <lwip/sockets.h>
#include <lwip/netdb.h>
#include <fcntl.h>
#include <unistd.h>
#include <memory>
#include <new>
#include <algorithm>
#include <charconv>
#include <cerrno>

namespace klp {
namespace {
constexpr unsigned long timeoutMs=15000;
void drop(int& fd){if(fd>=0){::close(fd);fd=-1;}}
bool again(){return errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR;}
bool number(std::string_view v,int& n){
  auto result=std::from_chars(v.data(),v.data()+v.size(),n);
  return !v.empty()&&result.ec==std::errc{}&&result.ptr==v.data()+v.size();
}
std::string lower(std::string_view input){std::string s(input);for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;}
}
int ftpPassivePort(std::string_view reply,bool extended){
  const auto left=reply.find('('),right=reply.find(')',left);
  if(left==std::string_view::npos||right==std::string_view::npos)return 0;
  auto v=reply.substr(left+1,right-left-1);
  if(extended){
    int port=0;if(v.size()<5||v[0]!=v[1]||v[0]!=v[2]||v.back()!=v[0]||
      !number(v.substr(3,v.size()-4),port)||port<1||port>65535)return 0;
    return port;
  }
  int nums[6]={};
  for(int i=0;i<6;++i){
    const auto comma=v.find(',');
    if((i==5)!=(comma==std::string_view::npos)||!number(v.substr(0,comma),nums[i])||nums[i]<0||nums[i]>255)return 0;
    if(i<5)v.remove_prefix(comma+1);
  }
  // Deliberately ignore the host in PASV. The control peer is the only
  // permitted data destination; do not allow FTP bounce/redirects.
  return nums[4]*256+nums[5];
}
bool ftpParseEntry(std::string_view line,bool machine,FtpEntry& out){
  bool directory=false;
  std::string_view name;
  if(machine){
    const auto split=line.find(' ');if(split==std::string_view::npos)return false;
    auto facts=lower(line.substr(0,split));
    if(facts.find("type=dir;")!=std::string::npos)directory=true;
    else if(facts.find("type=file;")==std::string::npos)return false;
    name=line.substr(split+1);
  }else{
    // Standard UNIX LIST: permission, links, owner, group, size, month,
    // day, time/year, then the rest of the line (including spaces).
    if(line.empty()||(line.front()!='d'&&line.front()!='-'))return false;
    directory=line.front()=='d';
    for(int i=0;i<8;++i){
      auto space=line.find_first_of(" \t");if(space==std::string_view::npos)return false;
      auto non=line.find_first_not_of(" \t",space);if(non==std::string_view::npos)return false;
      line.remove_prefix(non);
    }
    name=line;
  }
  if(!ftpName(name))return false;
  out={std::string(name),directory};return true;
}
bool FtpClient::alive(){
  if(!poll||poll())return true;
  error="Cancelled";return false;
}
bool FtpClient::wait(int fd,bool writing){
  unsigned long start=millis();
  while(millis()-start<timeoutMs){
    if(!alive())return false;
    fd_set set;FD_ZERO(&set);FD_SET(fd,&set);timeval time{0,100000};
    int n=select(fd+1,writing?nullptr:&set,writing?&set:nullptr,nullptr,&time);
    if(n>0)return true;
    if(n<0&&!again())break;
  }
  if(error.empty())error="FTP connection timed out";
  return false;
}
int FtpClient::open(uint32_t address,int port){
  int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
  if(fd<0)return -1;
  if(fcntl(fd,F_SETFL,O_NONBLOCK)!=0){drop(fd);return -1;}
  sockaddr_in target{};target.sin_family=AF_INET;target.sin_addr.s_addr=address;target.sin_port=htons(port);
  if(::connect(fd,reinterpret_cast<sockaddr*>(&target),sizeof(target))!=0){
    if((errno!=EINPROGRESS&&!again())||!wait(fd,true)){drop(fd);return -1;}
    int status=0;socklen_t len=sizeof(status);
    if(getsockopt(fd,SOL_SOCKET,SO_ERROR,&status,&len)!=0||status){drop(fd);return -1;}
  }
  return fd;
}
void FtpClient::close(){drop(control);pending.clear();}
bool FtpClient::sendLine(const std::string& command){
  if(control<0||command.find_first_of("\r\n")!=std::string::npos)return false;
  const auto wire=command+"\r\n";size_t sent=0;
  while(sent<wire.size()){
    if(!wait(control,true))return false;
    const int n=send(control,wire.data()+sent,wire.size()-sent,0);
    if(n>0)sent+=n;else if(n==0||!again())return false;
  }
  return true;
}
bool FtpClient::line(std::string& result){
  while(pending.size()<4096){
    auto newline=pending.find('\n');
    if(newline!=std::string::npos){
      result=pending.substr(0,newline);pending.erase(0,newline+1);
      if(!result.empty()&&result.back()=='\r')result.pop_back();
      return true;
    }
    if(!wait(control,false))return false;
    char buf[512];const int n=recv(control,buf,sizeof(buf),0);
    if(n>0)pending.append(buf,n);else if(n==0||!again())return false;
  }
  return false;
}
int FtpClient::reply(std::string& result){
  if(!line(result)||result.size()<4)return 0;
  int code=0;if(!number(std::string_view(result).substr(0,3),code))return 0;
  if(result[3]==' ')return code;
  if(result[3]!='-')return 0;
  const auto end=result.substr(0,3)+" ";
  for(int i=0;i<80;++i){if(!line(result))return 0;if(result.rfind(end,0)==0)return code;}
  return 0;
}
int FtpClient::command(const std::string& text,std::string& result){
  const int code=sendLine(text)?reply(result):0;
  if(!code)close();
  return code;
}
void FtpClient::updatePath(){
  std::string response;if(command("PWD",response)!=257)return;
  auto a=response.find('"'),b=response.find('"',a+1);
  if(a!=std::string::npos&&b!=std::string::npos&&b-a<=512)path=response.substr(a+1,b-a-1);
}
bool FtpClient::connect(const FtpConfig& config){
  close();error.clear();path="/";
  if(!config.ready()){error="Configure FTP server first";return false;}
  addrinfo hint{};hint.ai_family=AF_INET;hint.ai_socktype=SOCK_STREAM;
  addrinfo* addresses=nullptr;
  if(getaddrinfo(config.host.c_str(),nullptr,&hint,&addresses)!=0||!addresses){error="FTP host not found";return false;}
  peer=reinterpret_cast<sockaddr_in*>(addresses->ai_addr)->sin_addr.s_addr;freeaddrinfo(addresses);
  control=open(peer,config.port);
  std::string response;
  int code=control<0?0:reply(response);
  if(code==220){
    code=command("USER "+config.user,response);
    if(code==331)code=command("PASS "+config.password,response);
    if(code==230&&command("TYPE I",response)==200){updatePath();return connected();}
  }
  if(error.empty())error="FTP connection or login failed";
  close();return false;
}
int FtpClient::passive(){
  std::string response;int port=0;
  if(command("EPSV",response)==229)port=ftpPassivePort(response,true);
  if(!port&&command("PASV",response)==227)port=ftpPassivePort(response,false);
  return port?open(peer,port):-1;
}
bool FtpClient::transfer(const std::string& request,const Sink& sink){
  if(control<0)return false;
  int data=passive();
  if(data<0){if(error.empty())error="FTP passive connection failed";close();return false;}
  std::string response;const int code=command(request,response);
  if(code!=125&&code!=150){drop(data);error="FTP server refused command";if(code==0)close();return false;}
  constexpr size_t chunk=4096;
  std::unique_ptr<uint8_t[]> buf(new(std::nothrow) uint8_t[chunk]);
  bool ok=static_cast<bool>(buf);
  if(!ok)error="Not enough memory";
  while(ok){
    if(!wait(data,false)){ok=false;break;}
    const int n=recv(data,buf.get(),chunk,0);
    if(n==0)break;
    if(n<0){if(again())continue;ok=false;break;}
    ok=sink(buf.get(),static_cast<size_t>(n));
  }
  drop(data);
  if(ok){int final=reply(response);ok=final==226||final==250;}
  if(!ok){if(error.empty())error="FTP transfer failed";close();}
  return ok;
}
bool FtpClient::list(std::vector<FtpEntry>& entries,bool& truncated){
  error.clear();entries.clear();truncated=false;
  auto retrieve=[&](bool machine){
    std::string row;bool overflow=false;
    return transfer(machine?"MLSD":"LIST",[&](const uint8_t* bytes,size_t size){
      for(size_t i=0;i<size;++i){
        char ch=static_cast<char>(bytes[i]);
        if(ch=='\n'){
          if(!overflow){if(!row.empty()&&row.back()=='\r')row.pop_back();FtpEntry e;
            if(ftpParseEntry(row,machine,e)){if(entries.size()<256)entries.push_back(std::move(e));else truncated=true;}}
          row.clear();overflow=false;
        }else if(row.size()<1024&&!overflow)row+=ch;else overflow=true;
      }
      return true;
    });
  };
  if(!retrieve(true)){
    if(!connected()||error!="FTP server refused command")return false;
    error.clear();entries.clear();truncated=false;
    if(!retrieve(false))return false;
  }
  std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){return a.directory!=b.directory?a.directory>b.directory:a.name<b.name;});
  return true;
}
bool FtpClient::changeDirectory(const std::string& name){
  error.clear();std::string response;
  if(!ftpName(name)||command("CWD "+name,response)!=250){error="Cannot open FTP folder";return false;}
  updatePath();return true;
}
bool FtpClient::parent(){
  error.clear();std::string response;
  const int code=command("CDUP",response);
  if(code!=200&&code!=250){error="Cannot open parent folder";return false;}
  updatePath();return true;
}
bool FtpClient::download(const std::string& name,const Sink& sink){
  error.clear();if(!ftpName(name)){error="Invalid download name";return false;}
  return transfer("RETR "+name,sink);
}
}
