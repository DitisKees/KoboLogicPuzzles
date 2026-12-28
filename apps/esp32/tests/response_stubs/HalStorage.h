#pragma once
#include <string>
struct FakeStorage {
  bool exists(const char*) const {return false;}
  bool readFileToString(const char*,const std::string&,size_t,std::string&){return false;}
};
inline FakeStorage Storage;
