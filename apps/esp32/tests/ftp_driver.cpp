#include "../overlay/FtpClient.h"
#include <iostream>
#include <csignal>
int main(int argc,char** argv){
  if(argc!=4)return 10;
  std::signal(SIGPIPE,SIG_IGN);
  klp::FtpClient ftp;
  klp::FtpConfig config{"127.0.0.1","reader",argv[2],std::atoi(argv[1])};
  if(!ftp.connect(config)){std::cerr<<ftp.error;return 1;}
  std::vector<klp::FtpEntry> entries;bool truncated=false;
  if(!ftp.list(entries,truncated)){std::cerr<<ftp.error;return 2;}
  for(auto& e:entries)std::cout<<(e.directory?"D ":"F ")<<e.name<<"\n";
  if(truncated)return 5;
  if(!ftp.changeDirectory("Series")||!ftp.parent()){std::cerr<<ftp.error;return 3;}
  std::string payload;
  if(!ftp.download(argv[3],[&](const uint8_t* data,size_t n){payload.append(reinterpret_cast<const char*>(data),n);return true;})){
    std::cerr<<ftp.error;return 4;
  }
  std::cout<<payload;
}
