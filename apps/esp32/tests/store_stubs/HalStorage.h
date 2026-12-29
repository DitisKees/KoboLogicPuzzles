#pragma once
#include <map>
#include <string>
struct FakeStorage {
  std::map<std::string,std::string> files;
  bool exists(const char* path)const{return files.count(path)!=0;}
  bool ensureDirectoryExists(const char*)const{return true;}
  bool readFileToString(const char*,const std::string& path,size_t cap,std::string& out)const {
    auto it=files.find(path);if(it==files.end()||it->second.size()>cap)return false;
    out=it->second;return true;
  }
  bool writeFile(const char* path,const std::string& data){files[path]=data;return true;}
  bool replaceFile(const char* from,const char* to){auto it=files.find(from);if(it==files.end())return false;files[to]=it->second;files.erase(it);return true;}
  bool remove(const char* path){return files.erase(path)!=0;}
};
inline FakeStorage Storage;
