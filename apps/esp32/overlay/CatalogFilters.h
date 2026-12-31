#pragma once
#include "LibraryModel.h"
#include "RefreshPolicy.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cmath>

namespace klp {
inline bool supportedGame(const std::string& game) {return game=="logicgrid" || game=="fill-a-pix" || game=="nonogram" || game=="hashi" || game=="slitherlink" || game=="galaxies" || game=="link-a-pix" || shadingGame(game)||objectGame(game)||cellLoopGame(game)||regionGame(game)||triangleGame(game);}
inline const char* gameName(const std::string& game) {return game=="logicgrid"?"Logic Grid":game=="shakashaka"?"Shakashaka":game=="shikaku"?"Shikaku":game=="fillomino"?"Fillomino":game=="masyu"?"Masyu":game=="yajilin"?"Yajilin":game=="tents"?"Tents and Trees":game=="battleships"?"Battleships":game=="akari"?"Akari (Light Up)":game=="nurikabe"?"Nurikabe":game=="tapa"?"Tapa":game=="heyawake"?"Heyawake":game=="link-a-pix"?"Link-a-Pix":game=="galaxies"?"Galaxies":game=="slitherlink"?"Slitherlink":game=="hashi"?"Hashi":game=="nonogram"?"Nonogram":"Fill-a-Pix";}
inline constexpr std::array<const char*,18> games={"fill-a-pix","nonogram","hashi","slitherlink","galaxies","link-a-pix","nurikabe","tapa","heyawake","tents","battleships","akari","masyu","yajilin","shikaku","fillomino","shakashaka","logicgrid"};
inline bool validOrder(const std::string& value) {
  return value=="newest" || value=="oldest" || value=="random" || value=="balanced";
}
enum class FilterField { Width, Height, Difficulty, Solvability, Source };
inline constexpr std::array<const char*,5> filterNames={"widthFilter","heightFilter","difficultyFilter","solvabilityFilter","sourceFilter"};
inline const char* filterName(const std::string& game,size_t i) {return game=="slitherlink" && i==3?"tilingFilter":filterNames[i];}
// Validate the same list/range syntax as KOReader, with the A4 device's size cap.
inline std::string trim(std::string s) {
  auto first=s.find_first_not_of(" \t");
  if(first==std::string::npos) return {};
  return s.substr(first,s.find_last_not_of(" \t")-first+1);
}
inline bool normalizeFilter(FilterField field,std::string input,std::string& result) {
  if(input.size()>512) return false;
  input=trim(input);result.clear();
  if(input.empty()) return true;
  auto number=[field](const std::string& token,int& out) {
    auto t=trim(token);
    if(t.empty() || t.find_first_not_of(field==FilterField::Difficulty?"0123456789.":"0123456789")!=std::string::npos) return false;
    char* end=nullptr; double n=std::strtod(t.c_str(),&end);
    const int scale=field==FilterField::Difficulty?4:1;
    const int max=field==FilterField::Difficulty?20:field==FilterField::Solvability?6:maxGridSide;
    if(*end || n<1 || n>static_cast<double>(max)/scale || n*scale!=static_cast<int>(n*scale)) return false;
    out=static_cast<int>(n*scale);return true;
  };
  auto canonical=[field](int n) {
    if(field!=FilterField::Difficulty) return std::to_string(n);
    const char* fractions[]={"",".25",".5",".75"};
    return std::to_string(n/4)+fractions[n%4];
  };
  size_t start=0;
  while(start<=input.size()) {
    auto end=input.find(',',start);
    auto term=trim(input.substr(start,end==std::string::npos?end:end-start));
    if(term.empty()) return false;
    if(!result.empty()) result+=',';
    if(field==FilterField::Source) {
      if(term.size()>80 || term.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")!=std::string::npos) return false;
      result+=term;
    } else {
      auto dash=term.find('-');int a=0,b=0;
      if(!number(term.substr(0,dash),a)) return false;
      b=a;
      if(dash!=std::string::npos &&
        (field==FilterField::Solvability || !number(term.substr(dash+1),b) || b<a)) return false;
      result+=canonical(a);
      if(a!=b) result+="-"+canonical(b);
    }
    if(end==std::string::npos) break;
    start=end+1;
  }
  return result.size()<=512;
}
inline bool normalizeGameFilter(const std::string& game,FilterField field,std::string input,std::string& result) {
  if((game=="logicgrid"||smallShading(game)||cellLoopGame(game)||game=="fillomino")&&(field==FilterField::Width||field==FilterField::Height)) {
    if(!normalizeFilter(field,input,result))return false;
    size_t i=0;
    while(i<result.size()) {
      size_t end=result.find_first_of(",-",i);
      int n=std::atoi(result.c_str()+i);if(n<2||n>(game=="logicgrid"?8:12))return false;
      if(end==std::string::npos)break;
      i=end+1;
    }
    return true;
  }
  if(game=="logicgrid"&&field==FilterField::Solvability){result.clear();return trim(input).empty();}
  if((game!="logicgrid" && game!="hashi" && game!="slitherlink" && game!="galaxies" && game!="link-a-pix" && !shadingGame(game) && !objectGame(game) && !cellLoopGame(game) && !regionGame(game) && !triangleGame(game)) || (field!=FilterField::Difficulty && field!=FilterField::Solvability))
    return normalizeFilter(field,input,result);
  if(input.size()>512) return false;
  input=trim(input);result.clear();
  if(input.empty()) return true;
  size_t start=0;
  while(start<=input.size()) {
    auto end=input.find(',',start);auto term=trim(input.substr(start,end==std::string::npos?end:end-start));
    if(game=="slitherlink") {
      if(field==FilterField::Difficulty) {
        if(term!="easy" && term!="normal" && term!="tricky" && term!="hard") return false;
      } else if(!validLoopTiling(term)) return false;
    } else if(field==FilterField::Difficulty) {
      if(term!="easy" && term!="medium" && term!="hard" && term!="expert" && !(game=="logicgrid"&&term=="unknown")) return false;
    } else if(term!="basic_logic" && term!="advanced_logic" && term!="bounded_lookahead" && term!="requires_search" && (term!="unknown" || game=="nurikabe")) return false;
    if(!result.empty()) result+=',';
    result+=term;
    if(end==std::string::npos) break;
    start=end+1;
  }
  return true;
}
inline const std::vector<std::pair<std::string,std::string>>& ratingOptions(std::string_view game,bool difficulty) {
  static const std::vector<std::pair<std::string,std::string>> difficulties={{"easy","Easy"},{"medium","Medium"},{"hard","Hard"},{"expert","Expert"}};
  static const std::vector<std::pair<std::string,std::string>> hashi={{"basic_logic","Basic logic"},{"advanced_logic","Advanced logic"},{"bounded_lookahead","Bounded lookahead"},{"requires_search","Requires search"},{"unknown","Unknown"}};
  static const std::vector<std::pair<std::string,std::string>> nonogram={{"1","Trivial"},{"2","Line logic"},{"3","Moderate lookahead"},{"4","Deep lookahead"},{"5","Some guessing"},{"6","Much guessing"}};
  static const std::vector<std::pair<std::string,std::string>> loopDifficulty={{"easy","Easy"},{"normal","Normal"},{"tricky","Tricky"},{"hard","Hard"}};
  static const std::vector<std::pair<std::string,std::string>> tilings={
    {"square","Squares"},{"triangular","Triangles"},{"honeycomb","Honeycomb"},{"snub-square","Snub-Square"},
    {"cairo","Cairo pentagons"},{"great-hexagonal","Great-Hexagonal"},{"octagonal","Octagons and squares"},
    {"kites","Kites"},{"floret","Floret"},{"dodecagonal","Dodecagonal"},{"great-dodecagonal","Great-Dodecagonal"},
    {"penrose-kite-dart","Penrose kites and darts"},{"penrose-rhombs","Penrose rhombs"},
    {"great-great-dodecagonal","Great-Great-Dodecagonal"},{"kagome","Kagome (triangles and hexagons)"},
    {"compass-dodecagonal","Compass-Dodecagonal"},{"hats","Hats"},{"spectres","Spectres"},{"altair","Altair"},
    {"snowflake","Snowflake"},{"laves","Laves"},{"rhombille","Rhombille"},{"septistar","Septistar"}
  };
  if(game=="logicgrid") {
    static const std::vector<std::pair<std::string,std::string>> levels={{"easy","Easy"},{"medium","Medium"},{"hard","Hard"},{"expert","Expert"},{"unknown","Unknown"}},none;
    return difficulty?levels:none;
  }
  if(game=="fill-a-pix" || (game=="nonogram"&&difficulty)) {static const std::vector<std::pair<std::string,std::string>> none;return none;}
  if(game=="slitherlink") return difficulty?loopDifficulty:tilings;
  if(game=="nurikabe"&&!difficulty) {static const std::vector<std::pair<std::string,std::string>> logic(hashi.begin(),hashi.end()-1);return logic;}
  return difficulty?difficulties:(game=="hashi"||game=="galaxies"||game=="link-a-pix"||shadingGame(game)||objectGame(game)||cellLoopGame(game)||regionGame(game)||triangleGame(game))?hashi:nonogram;
}
// Catalog rows and downloaded definitions share the same rating vocabulary.
inline std::string ratingLabel(std::string_view game,bool difficulty,std::string_view id,std::string fallback) {
  for(const auto& option:ratingOptions(game,difficulty)) if(option.first==id) return option.second;
  return fallback;
}
inline std::string singleRatingId(std::string_view game,bool difficulty,std::string_view id) {
  for(const auto& option:ratingOptions(game,difficulty)) if(option.first==id) return option.first;
  return {};
}
inline int exactRating(double value,int scale,int low,int high) {
  if(!std::isfinite(value) || value<low || value>high || value*scale!=static_cast<int>(value*scale)) return 0;
  return static_cast<int>(value*scale);
}
// The source can omit any of these fields. Missing or unsupported ratings
// remain unknown; they must never make the entire puzzle unreadable.
struct RatingInput {
  double difficulty=0,solvability=0,quality=0,complexity=-1;
  std::string namedDifficulty{},namedSolvability{};
};
template<typename Puzzle>
void assignRatings(Puzzle& p,const RatingInput& value) {
  if(p.game=="nonogram") {
    p.difficultyQuarter=exactRating(value.difficulty,4,1,5);
    p.solvability=exactRating(value.solvability,1,1,6);
  } else if(p.game=="slitherlink" || p.game=="fill-a-pix") {
    if(p.game=="slitherlink") p.loopDifficulty=singleRatingId(p.game,true,value.namedDifficulty);
    // Slitherlink's existing filter uses this field for tiling, not logic.
    p.namedSolvability=singleRatingId("hashi",false,value.namedSolvability);
  } else {
    p.namedDifficulty=singleRatingId(p.game,true,value.namedDifficulty);
    p.namedSolvability=singleRatingId(p.game,false,value.namedSolvability);
  }
  if(p.game=="nonogram" || p.game=="fill-a-pix") {
    p.qualityHundredths=std::isfinite(value.quality) && value.quality>0 && value.quality<=5?
      static_cast<int>(std::lround(value.quality*100)):0;
    p.complexityPercent=p.game=="fill-a-pix" && std::isfinite(value.complexity) &&
      value.complexity>=0 && value.complexity<=100 && value.complexity==static_cast<int>(value.complexity)?
      static_cast<int>(value.complexity):-1;
  }
}
inline std::string starRating(int hundredths) {
  if(hundredths<=0 || hundredths>500) return "unrated";
  std::string result=std::to_string(hundredths/100);
  if(hundredths%100) {
    result+="."+std::to_string((hundredths%100)/10);
    if(hundredths%10) result+=std::to_string(hundredths%10);
  }
  return result+"/5";
}
template<typename Puzzle>
std::string puzzleRatings(const Puzzle& p) {
  std::string result;
  auto append=[&](std::string value) {
    if(!result.empty()) result+=" | ";
    result+=std::move(value);
  };
  if(p.game=="nonogram") {
    append("Difficulty "+starRating(p.difficultyQuarter>=4 && p.difficultyQuarter<=20?p.difficultyQuarter*25:0));
    append(ratingLabel(p.game,false,std::to_string(p.solvability),"Solvability unknown"));
  } else if(p.game=="slitherlink") {
    append("Difficulty "+ratingLabel(p.game,true,p.loopDifficulty,"unrated"));
    append(ratingLabel(p.game,false,p.loopTiling,"Tiling unknown"));
    append(p.namedSolvability=="unknown"?"Solvability unknown":ratingLabel("hashi",false,p.namedSolvability,"Solvability unknown"));
  } else if(p.game!="fill-a-pix") {
    append("Difficulty "+ratingLabel(p.game,true,p.namedDifficulty,"unrated"));
    append(p.namedSolvability=="unknown"?"Solvability unknown":ratingLabel(p.game,false,p.namedSolvability,"Solvability unknown"));
  }
  if(p.game=="fill-a-pix")
    append(p.namedSolvability=="unknown"?"Solvability unknown":ratingLabel("hashi",false,p.namedSolvability,"Solvability unknown"));
  if((p.game=="nonogram" || p.game=="fill-a-pix") && p.qualityHundredths>0 && p.qualityHundredths<=500)
    append("Quality "+starRating(p.qualityHundredths));
  if(p.game=="fill-a-pix" && p.complexityPercent>=0 && p.complexityPercent<=100)
    append("Complexity "+std::to_string(p.complexityPercent)+"%");
  return result;
}
inline bool selectedOption(const std::string& list,const std::string& id) {
  return (","+list+",").find(","+id+",")!=std::string::npos;
}
inline std::string namedSelection(const std::string& list,const std::vector<std::pair<std::string,std::string>>& options) {
  if(list.empty())return "Any";
  std::string result;size_t matched=0;
  for(const auto& option:options)if(selectedOption(list,option.first)){
    if(!result.empty())result+=", ";
    result+=option.second;++matched;
  }
  const size_t count=1+std::count(list.begin(),list.end(),',');
  if(matched!=count)return std::to_string(count)+" selected";
  return result;
}
struct CatalogFilters {
  std::array<std::string,5> values{};
  std::string order="newest";
  std::string variant; // Galaxies: empty, picture, or classic.
  int queue=0;  // Opt in, never silently consume scarce SD/library capacity.
  bool valid(const std::string& game) const {
    if(!supportedGame(game) || !validOrder(order) || queue<0 || queue>20) return false;
    if(!variant.empty() && !(game=="galaxies"&&(variant=="picture"||variant=="classic")) && !(game=="logicgrid"&&(variant=="nl"||variant=="en")))return false;
    if(game=="fill-a-pix" && (!values[2].empty() || !values[3].empty())) return false;
    for(size_t i=0;i<values.size();++i) {
      std::string normalized;
      if(!normalizeGameFilter(game,static_cast<FilterField>(i),values[i],normalized) || normalized!=values[i]) return false;
    }
    return true;
  }
  std::string value(size_t i,const std::string& game="") const {
    if(i<2 && values[i].empty()) return game=="logicgrid"?"2-8":(smallShading(game)||cellLoopGame(game)||game=="fillomino")?"2-12":"1-"+std::to_string(maxGridSide);
    return values[i];
  }
};
inline bool validTitleLanguage(std::string_view code) {
  if(code=="original")return true;
  if(code.size()<2||code.size()>16||code.front()<'a'||code.front()>'z'||code.back()=='-')return false;
  bool hyphen=false;
  for(char c:code){if(c=='-'){if(hyphen)return false;hyphen=true;}else {if(c<'a'||c>'z')return false;hyphen=false;}}
  return true;
}
struct Preferences {
  CatalogFilters fill,nonogram,hashi,slitherlink,galaxies,linkapix,nurikabe,tapa,heyawake,tents,battleships,akari,masyu,yajilin,shikaku,fillomino,shakashaka,logicgrid;
  bool hideSolved=false,removeSyncedSolved=false;
  int fullRefreshInterval=defaultFullRefreshInterval;
  bool edgeGesturesInPuzzles=false;
  std::array<bool,games.size()> hiddenGames{};
  bool hidden(std::string_view game)const {
    for(size_t i=0;i<games.size();++i)if(game==games[i])return hiddenGames[i];
    return false;
  }
  bool hiddenId(std::string_view id)const {
    for(size_t i=0;i<games.size();++i)if(hiddenGames[i]&&id.substr(0,std::char_traits<char>::length(games[i])+1)==std::string(games[i])+"-")return true;
    return false;
  }
  bool visibilityValid()const {return std::find(hiddenGames.begin(),hiddenGames.end(),false)!=hiddenGames.end();}
  bool setHidden(std::string_view game,bool value){
    for(size_t i=0;i<games.size();++i)if(game==games[i]){
      const bool previous=hiddenGames[i];hiddenGames[i]=value;
      if(!visibilityValid()){hiddenGames[i]=previous;return false;}return true;
    }
    return false;
  }
  std::string firstVisible()const {for(auto game:games)if(!hidden(game))return game;return games[0];}
  std::string titleLanguage="en";
  std::string lastPlayed;
  CatalogFilters& forGame(const std::string& game) {return game=="logicgrid"?logicgrid:game=="shakashaka"?shakashaka:game=="shikaku"?shikaku:game=="fillomino"?fillomino:game=="masyu"?masyu:game=="yajilin"?yajilin:game=="tents"?tents:game=="battleships"?battleships:game=="akari"?akari:game=="nurikabe"?nurikabe:game=="tapa"?tapa:game=="heyawake"?heyawake:game=="link-a-pix"?linkapix:game=="galaxies"?galaxies:game=="slitherlink"?slitherlink:game=="hashi"?hashi:game=="nonogram"?nonogram:fill;}
  const CatalogFilters& forGame(const std::string& game) const {return game=="logicgrid"?logicgrid:game=="shakashaka"?shakashaka:game=="shikaku"?shikaku:game=="fillomino"?fillomino:game=="masyu"?masyu:game=="yajilin"?yajilin:game=="tents"?tents:game=="battleships"?battleships:game=="akari"?akari:game=="nurikabe"?nurikabe:game=="tapa"?tapa:game=="heyawake"?heyawake:game=="link-a-pix"?linkapix:game=="galaxies"?galaxies:game=="slitherlink"?slitherlink:game=="hashi"?hashi:game=="nonogram"?nonogram:fill;}
};
}
