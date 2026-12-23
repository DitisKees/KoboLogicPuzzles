#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace klp {
// Download names map to /books only. Reject FAT aliases, trailing spaces
// and dots, hidden paths, alternate separators and control characters.
inline bool ftpName(std::string_view name) {
  if(name.empty()||name.size()>240||name.front()=='.'||name.front()==' '||
     name.back()=='.'||name.back()==' '||name.find_first_of("/\\:~*?\"<>|")!=std::string_view::npos)return false;
  for(unsigned char c:name)if(c<32||c==127)return false;
  return true;
}
}
