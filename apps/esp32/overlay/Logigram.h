#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>
namespace klp {
struct LogigramCategory { std::string label; std::vector<std::string> values; };
struct Logigram {
  std::vector<LogigramCategory> categories;
  std::vector<std::string> hints;
  std::string story,language;
  int cells(int n)const {return categories.size()*(categories.size()-1)/2*n*n;}
  bool valid(int n,int k,std::string_view answer)const {
    if(n<2||n>8||k<2||k>8||categories.size()!=static_cast<size_t>(k)||hints.empty()||hints.size()>200||story.size()>40000)return false;
    for(const auto& cat:categories) {
      if(cat.label.empty()||cat.values.size()!=static_cast<size_t>(n))return false;
      for(int i=0;i<n;++i)if(cat.values[i].empty()||std::find(cat.values.begin(),cat.values.begin()+i,cat.values[i])!=cat.values.begin()+i)return false;
    }
    for(const auto& hint:hints)if(hint.empty()||hint.size()>16000)return false;
    if(answer.size()!=static_cast<size_t>(cells(n))||answer.find_first_not_of("+x")!=std::string_view::npos)return false;
    for(int start=0;start<cells(n);start+=n*n)for(int r=0;r<n;++r) {
      int row=0,col=0;
      for(int c=0;c<n;++c){row+=answer[start+r*n+c]=='+';col+=answer[start+c*n+r]=='+';}
      if(row!=1||col!=1)return false;
    }
    return true;
  }
  std::string blank(int n)const{return std::string(cells(n),'.')+std::string(hints.size(),'0');}
  bool validMarks(int n,std::string_view answer,std::string_view marks,bool complete=false)const {
    const auto len=static_cast<size_t>(cells(n));
    if(marks.size()!=len+hints.size()||marks.substr(0,len).find_first_not_of(".+x")!=std::string_view::npos||
        marks.substr(len).find_first_not_of("01")!=std::string_view::npos)return false;
    if(!complete)return true;
    if(answer.size()!=len)return false;
    for(size_t i=0;i<len;++i)if((answer[i]=='+')!=(marks[i]=='+'))return false;
    return true;
  }
};
}
