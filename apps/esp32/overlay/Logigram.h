#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>
namespace klp {
struct LogigramAssists {
  bool exclude=false,last=false,propagate=false;
};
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
  // Canonical pair-major relation lookup, independent of grid presentation.
  int relationIndex(int n,int a,int r,int b,int c) const {
    if(a>b){std::swap(a,b);std::swap(r,c);}
    const int k=static_cast<int>(categories.size());
    return (a*(2*k-a-1)/2+b-a-1)*n*n+r*n+c;
  }
  // Mechanical conveniences only: do not access the solution or clues.
  // Collect proposals from an unchanged snapshot and reject conflicts.
  void applyAssists(int n,std::string& marks,const LogigramAssists& options) const {
    if(!options.exclude&&!options.last&&!options.propagate)return;
    const int k=static_cast<int>(categories.size()),total=cells(n);
    std::string proposals(total,'.');
    for(;;){
      std::fill(proposals.begin(),proposals.end(),'.');
      auto propose=[&](int i,char v){
        if(marks[i]!='.')return;
        if(proposals[i]=='.')proposals[i]=v;
        else if(proposals[i]!=v)proposals[i]='?';
      };
      int base=0;
      for(int a=0;a<k-1;++a)for(int b=a+1;b<k;++b,base+=n*n){
        int ry[8]={},cy[8]={},rb[8]={},cb[8]={},rl[8]={},cl[8]={};
        for(int r=0;r<n;++r)for(int c=0;c<n;++c){
          const int i=base+r*n+c;
          if(marks[i]=='+'){++ry[r];++cy[c];}
          else if(marks[i]=='.'){++rb[r];++cb[c];rl[r]=cl[c]=i;}
        }
        if(options.last)for(int i=0;i<n;++i){
          if(!ry[i]&&rb[i]==1)propose(rl[i],'+');
          if(!cy[i]&&cb[i]==1)propose(cl[i],'+');
        }
        for(int r=0;r<n;++r)for(int c=0;c<n;++c){
          if(marks[base+r*n+c]!='+'||ry[r]!=1||cy[c]!=1)continue;
          if(options.exclude)for(int j=0;j<n;++j){propose(base+r*n+j,'x');propose(base+j*n+c,'x');}
          if(options.propagate)for(int other=0;other<k;++other){
            if(other==a||other==b)continue;
            for(int v=0;v<n;++v){
              int i=relationIndex(n,a,r,other,v),j=relationIndex(n,b,c,other,v);
              if(marks[i]!='.')propose(j,marks[i]);
              if(marks[j]!='.')propose(i,marks[j]);
            }
          }
        }
      }
      bool changed=false;
      for(base=0;base<total;base+=n*n){
        int ry[8]={},cy[8]={};
        for(int r=0;r<n;++r)for(int c=0;c<n;++c){
          const int i=base+r*n+c;
          if(marks[i]=='+'||proposals[i]=='+'){++ry[r];++cy[c];}
        }
        for(int r=0;r<n;++r)for(int c=0;c<n;++c){
          const int i=base+r*n+c;const char v=proposals[i];
          if(v=='x'||(v=='+'&&ry[r]==1&&cy[c]==1)){marks[i]=v;changed=true;}
        }
      }
      if(!changed)return;
    }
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
