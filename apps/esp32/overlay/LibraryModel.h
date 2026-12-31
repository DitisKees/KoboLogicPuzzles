#pragma once
#include "FillAPix.h"
#include <string>
#include <vector>

namespace klp {
inline bool safeId(std::string_view id) {
  for(std::string_view game:{"nurikabe","tapa","heyawake","tents","battleships","akari","masyu","yajilin","shikaku","fillomino","shakashaka","logicgrid"})
    if(id.substr(0,game.size())==game && id.size()==game.size()+65 && id[game.size()]=='-')
      return id.substr(game.size()+1).find_first_not_of("0123456789abcdef")==std::string_view::npos;
  if(id.substr(0,11)=="link-a-pix-") return id.size()==75 && id.substr(11).find_first_not_of("0123456789abcdef")==std::string_view::npos;
  if(id.substr(0,9)=="galaxies-") return id.size()==73 && id.substr(9).find_first_not_of("0123456789abcdef")==std::string_view::npos;
  if(id.substr(0,12)=="slitherlink-") return id.size()==76 && id.substr(12).find_first_not_of("0123456789abcdef")==std::string_view::npos;
  if(id.substr(0,12)=="hashi-local-") return id.size()==76 && id.substr(12).find_first_not_of("0123456789abcdef")==std::string_view::npos;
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
  if(key.substr(0,10)=="logicgrid-")return safeId(key);
  if(key.substr(0,11)=="shakashaka-")return safeId(key);
  if(key.substr(0,8)=="shikaku-"||key.substr(0,10)=="fillomino-")return safeId(key);
  if(key.substr(0,6)=="masyu-"||key.substr(0,8)=="yajilin-")return safeId(key);
  if(key.substr(0,6)=="tents-"||key.substr(0,12)=="battleships-"||key.substr(0,6)=="akari-")return safeId(key);
  if(key.substr(0,9)=="nurikabe-"||key.substr(0,5)=="tapa-"||key.substr(0,9)=="heyawake-")return safeId(key);
  if(key.substr(0,11)=="link-a-pix-") return safeId(key);
  if(key.substr(0,9)=="galaxies-") return safeId(key);
  if(key.substr(0,12)=="slitherlink:") {auto tail=key.substr(12);return (tail.size()==64 && tail.find_first_not_of("0123456789abcdef")==std::string_view::npos) || (tail.substr(0,12)=="slitherlink-" && safeId(tail));}
  if(key.substr(0,12)=="hashi-local-") return safeId(key);
  if(key.substr(0,20)=="nonogram-collection-") return safeId(key);
  return key.size()>11 && key.size()<=110 && key.substr(0,11)=="fill-a-pix:" &&
      key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-:")==std::string_view::npos;
}
inline std::string gameOfId(std::string_view id) {
  if(!safeId(id)) return "";
  for(std::string_view game:{"nurikabe","tapa","heyawake","tents","battleships","akari","masyu","yajilin","shikaku","fillomino","shakashaka","logicgrid"})if(id.substr(0,game.size())==game)return std::string(game);
  return id.substr(0,11)=="link-a-pix-"?"link-a-pix":id.substr(0,9)=="galaxies-"?"galaxies":id.substr(0,12)=="slitherlink-"?"slitherlink":id.substr(0,12)=="hashi-local-"?"hashi":id.substr(0,9)=="nonogram-"?"nonogram":"fill-a-pix";
}
inline bool identityMatches(std::string_view id,std::string_view key,const std::string& game) {
  return gameOfId(id)==game && validKey(key) && (game=="slitherlink"?key.substr(0,12)=="slitherlink:":(game=="logicgrid"||game=="hashi"||game=="galaxies"||game=="link-a-pix"||shadingGame(game)||objectGame(game)||cellLoopGame(game)||regionGame(game)||triangleGame(game))?id==key:
      game=="nonogram"?key.substr(0,20)=="nonogram-collection-":key.substr(0,11)=="fill-a-pix:");
}
inline std::string blankMarks(const FillDefinition& d) {
  if(d.logicgrid())return d.logigram.blank(d.width);
  return d.shakashaka()?d.triangles.blank():d.regions()?d.region.blank():d.cellLoops()?d.cellLoop.blank():d.objects()?d.object.blank():d.shading()?d.shade.blank():d.galaxies()?d.galaxy.blank():d.slitherlink()?d.loop.blank():d.hashi()?d.hashiGraph().blank():std::string(d.width*d.height,'.');
}
inline bool validBoardMarks(const FillDefinition& d,std::string_view marks,bool completed=false) {
  if(d.logicgrid())return d.logigram.validMarks(d.width,d.solution,marks,completed);
  if(d.shakashaka())return d.triangles.validMarks(marks,completed);
  if(d.regions())return d.region.validMarks(marks,completed);
  if(d.cellLoops())return d.cellLoop.validMarks(marks,completed);
  if(d.objects())return d.object.validMarks(marks,completed);
  if(d.shading())return d.shade.validMarks(marks,completed);
  if(d.linkapix()) return d.link.validMarks(marks,completed);
  if(d.galaxies()) return d.galaxy.validMarks(marks,completed);
  if(d.slitherlink()) return d.loop.validMarks(marks,completed);
  if(d.hashi()) return d.hashiGraph().validMarks(marks,completed);
  FillAPix::Board board;
  if(!FillAPix::parseApiMarks(marks,d.width*d.height,board)) return false;
  if(!completed) return true;
  FillAPix puzzle(d);puzzle.load(board);return puzzle.solved();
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
// Only a clean, completed record with an acknowledged server revision is
// eligible to be skipped or removed. Dirty/conflicted solutions need sync.
inline bool syncedSolved(bool completed,bool dirty,bool conflict,std::string_view revision) {
  return completed && !dirty && !conflict && !revision.empty() && validRevision(revision);
}
struct SavedBoard {
  FillDefinition definition;
  std::string origin, marks, revision, conflictRevision;
  bool dirty=false, conflict=false, completed=false;
  bool valid() const {
    return definition.valid() && identityMatches(definition.id,definition.key,definition.game) &&
        validOrigin(origin) && validRevision(revision) && validRevision(conflictRevision) &&
        (!conflict || dirty) && (conflict || conflictRevision.empty()) &&
        (dirty || !revision.empty() || (!completed && marks==blankMarks(definition))) &&
        validBoardMarks(definition,marks,completed);
  }
  bool syncedSolved() const { return klp::syncedSolved(completed,dirty,conflict,revision); }
  bool matchesSyncedSolved(std::string_view server,std::string_view confirmedRevision) const {
    return syncedSolved() && origin==server && revision==confirmedRevision;
  }
  bool updateMarks(const FillAPix& puzzle) {
    return updateMarks(FillAPix::apiMarks(puzzle.marks),puzzle.solved());
  }
  bool updateMarks(std::string next,bool solved) {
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
    local.marks=blankMarks(local.definition);
    local.completed=false;
  } else {
    if(remote.revision.empty() || !validRevision(remote.revision) ||
        !validBoardMarks(local.definition,remote.marks,remote.completed)) return false;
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
