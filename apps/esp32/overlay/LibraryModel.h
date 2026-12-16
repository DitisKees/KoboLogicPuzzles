#pragma once
#include "FillAPix.h"
#include <string>
#include <vector>

namespace klp {
inline bool safeId(std::string_view id) {
  if(id.substr(0,16)=="nonogram-webpbn-")
    return id.size()>16 && id.size()<=26 && id[16]!='0' && id.substr(16).find_first_not_of("0123456789")==std::string_view::npos &&
      (id.size()<26 || id.substr(16)<="2147483647");
  if(id.substr(0,20)=="nonogram-collection-")
    return id.size()==84 && id.substr(20).find_first_not_of("0123456789abcdef")==std::string_view::npos;
  if(id.size()<=11 || id.size()>100 || id.substr(0,11)!="fill-a-pix-") return false;
  return id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")==std::string_view::npos;
}
inline bool validRevision(std::string_view revision) {
  return revision.empty() || (revision.size()==32 &&
      revision.find_first_not_of("0123456789abcdef")==std::string_view::npos);
}
inline bool validKey(std::string_view key) {
  if(key.substr(0,20)=="nonogram-collection-") return safeId(key);
  return key.size()>11 && key.size()<=110 && key.substr(0,11)=="fill-a-pix:" &&
      key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-:")==std::string_view::npos;
}
inline bool validOrigin(std::string_view url) {
  const size_t start=url.substr(0,8)=="https://"?8:url.substr(0,7)=="http://"?7:0;
  if(!start || url.size()<=start || url.size()>200) return false;
  auto host=url.substr(start);
  if(host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:")!=std::string_view::npos)
    return false;
  auto colon=host.find(':');
  if(colon!=std::string_view::npos) {
    auto port=host.substr(colon+1);
    if(port.empty() || port.size()>5 || port.find_first_not_of("0123456789")!=std::string_view::npos) return false;
    int value=0; for(char c:port) value=value*10+c-'0';
    if(value<1 || value>65535) return false;
    host=host.substr(0,colon);
  }
  return !host.empty() && host.front()!='.' && host.front()!='-' && host.back()!='.' && host.back()!='-';
}
struct ServerConfig {
  std::string origin, token;
  bool valid() const {
    return validOrigin(origin) && (token.empty() || (origin.substr(0,8)=="https://" && token.size()==64 &&
        token.find_first_not_of("0123456789abcdefABCDEF")==std::string::npos));
  }
};
struct SavedBoard {
  FillDefinition definition;
  std::string origin, marks, revision, conflictRevision;
  bool dirty=false, conflict=false, completed=false;
  bool valid() const {
    FillAPix::Board board;
    return definition.valid() && safeId(definition.id) && validKey(definition.key) &&
        (definition.nonogram()==(definition.id.substr(0,9)=="nonogram-")) &&
        (definition.nonogram()==(definition.key.substr(0,9)=="nonogram-")) &&
        validOrigin(origin) && validRevision(revision) && validRevision(conflictRevision) &&
        (!conflict || dirty) && (conflict || conflictRevision.empty()) &&
        (dirty || !revision.empty() || (!completed && marks.find_first_not_of('.')==std::string::npos)) &&
        FillAPix::parseApiMarks(marks,definition.width*definition.height,board);
  }
  bool updateMarks(const FillAPix& puzzle) {
    auto next=FillAPix::apiMarks(puzzle.marks);
    bool solved=puzzle.solved();
    if(next==marks && solved==completed) return false;
    marks=std::move(next); completed=solved; dirty=true; return true;
  }
  void acknowledge(std::string rev) {
    revision=std::move(rev); dirty=conflict=false; conflictRevision.clear();
  }
  void markConflict(std::string rev) {
    dirty=conflict=true; conflictRevision=std::move(rev);
  }
};
struct RemoteProgress {
  std::string marks, revision;
  bool completed=false, exists=false;
};
// Apply only a verified pull. An unchanged local record with an absent server
// revision is left intact if it previously contained a backup.
inline bool applyPull(SavedBoard& local,const RemoteProgress& remote,bool resolve=false) {
  if(local.dirty && !resolve) return false;
  if(!remote.exists && !local.revision.empty() && !resolve) return false;
  if(!remote.exists) {
    local.marks.assign(local.definition.width*local.definition.height,'.');
    local.completed=false;
  } else {
    FillAPix::Board parsed;
    if(remote.revision.empty() || !validRevision(remote.revision) ||
        !FillAPix::parseApiMarks(remote.marks,local.definition.width*local.definition.height,parsed)) return false;
    local.marks=remote.marks; local.completed=remote.completed;
  }
  local.acknowledge(remote.revision);
  return true;
}
inline std::string urlEncode(std::string_view text) {
  static constexpr char hex[]="0123456789ABCDEF";
  std::string out;
  for(unsigned char c:text) {
    if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~') out+=c;
    else {out+='%';out+=hex[c>>4];out+=hex[c&15];}
  }
  return out;
}
}
