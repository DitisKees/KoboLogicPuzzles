#pragma once
#include "GridMarks.h"
#include <string>
#include <string_view>

namespace klp {
// Original sample: a heart. Each number counts black cells in its clipped 3x3 neighbourhood.
class FillAPix : public GridMarks<10, 10> {
 public:
  static constexpr int side = width;
  using Mark = klp::Mark;
  static constexpr Mark Unknown = Mark::Unknown, Black = Mark::Black, White = Mark::White;
  static constexpr std::array<std::string_view, side> picture = {
      "..........", ".###..###.", "##########", "##########", ".########.",
      "..######..", "...####...", "....##....", "..........", ".........."};
  enum class ClueState { Open, Matched, Satisfied, Conflict };
  struct Counts { int black = 0, undecided = 0; };
  struct Check { int conflicts = 0, unfinished = 0, errors = 0, remaining = 0, firstError = -1; };

  int clue(int x, int y) const {
    int count = 0;
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx)
        if (inBounds(x+dx,y+dy) && picture[y+dy][x+dx] == '#') ++count;
    return count;
  }
  Counts counts(int x, int y) const {
    Counts result;
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx)
        if (inBounds(x+dx,y+dy)) {
          const auto mark = at({x+dx,y+dy});
          result.black += mark == Black;
          result.undecided += mark == Unknown;
        }
    return result;
  }
  ClueState clueState(int x, int y) const {
    const auto c = counts(x, y);
    const int target = clue(x, y);
    if (c.black == target) return c.undecided ? ClueState::Matched : ClueState::Satisfied;
    if (c.black > target || c.black + c.undecided < target) return ClueState::Conflict;
    return ClueState::Open;
  }
  // Same completion rule as KOReader: all clues match; crossing every remaining
  // white square is optional. No comparison to the solution for completion.
  bool solved() const {
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
        if (counts(x,y).black != clue(x,y)) return false;
    return true;
  }
  Check check() const {
    Check result;
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const auto state = clueState(x,y);
        result.conflicts += state == ClueState::Conflict;
        result.unfinished += state == ClueState::Conflict || state == ClueState::Open;
        const auto mark = at({x,y});
        const bool black = picture[y][x] == '#';
        if ((mark == Black && !black) || (mark == White && black)) {
          ++result.errors;
          if (result.firstError == -1) result.firstError = y*width+x;
        }
        result.remaining += mark == Unknown && black;
      }
    return result;
  }

  static std::string serialize(const Board& board) {
    std::string out = "KLP-FAP-1\n";
    for (auto m : board) out += static_cast<char>('0'+static_cast<uint8_t>(m));
    return out;
  }
  std::string serialize() const { return serialize(marks); }
  static bool parse(std::string_view data, Board& output) {
    constexpr std::string_view prefix = "KLP-FAP-1\n";
    if(data.size()!=prefix.size()+cells || data.substr(0,prefix.size())!=prefix) return false;
    Board next{};
    for(int i=0;i<cells;++i) {
      char c=data[prefix.size()+i];
      if(c<'0'||c>'2') return false;
      next[i]=static_cast<Mark>(c-'0');
    }
    output=next;
    return true;
  }
  bool restore(std::string_view data) {
    Board next{};
    if (!parse(data, next)) return false;
    load(next);
    return true;
  }
};
}  // namespace klp
