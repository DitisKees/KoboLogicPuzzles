-- Shared rule-based progress cases mirrored by ESP32 host tests.
local Akari = require("kobologicpuzzles/akariboard")

local function fixture(width, height, clues)
    return { width = width, height = height, title = "Akari progress fixture", clues = clues }
end

local function check(puzzle, marks, done, total, unlit, satisfied, conflicts, solved)
    local board = Akari:new(puzzle, marks)
    local stats = board.stats
    local actual, possible = Akari.progress(puzzle, marks)
    assert(actual == done and possible == total, marks .. ": unexpected progress")
    assert(stats.safeLit + stats.satisfied == done and stats.white + stats.numbered == total)
    assert(stats.unlit == unlit and stats.satisfied == satisfied and stats.conflicts == conflicts)
    assert(board:isComplete() == solved)
    assert((actual == possible) == solved)
end

local p = fixture(4, 2, {-2,1,-1,-2,-2,-2,-2,-2})
check(p, "........", 0,7,6,0,0,false)
check(p, "x..xxxxx", 0,7,6,0,1,false) -- crossing every white cell cannot solve it
check(p, "#.......", 3,7,4,1,0,false) -- one lamp lights two cells and satisfies one clue
check(p, "#......#", 7,7,0,1,0,true) -- no need to cross illuminated cells
check(p, "#..xxxx#", 7,7,0,1,0,true)
check(p, "#...#..#", 1,7,0,1,3,false) -- all three lamps are mutually conflicting
local noClues = fixture(3,3,{-2,-2,-2,-2,-2,-2,-2,-2,-2})
check(noClues, "#...#.#..", 5,9,0,0,2,false) -- valid lamp's cross overlaps conflicting rays
check(noClues, "xxxxxxxxx", 0,9,9,0,0,false)
local zero = fixture(3,1,{0,-2,-2})
check(zero, "...", 1,3,2,1,0,false)
check(zero, ".x.", 1,3,2,1,0,false)
check(zero, ".#.", 2,3,0,0,1,false) -- illuminated everywhere, but zero clue is violated
check(zero, "..#", 3,3,0,1,0,true)
local positive = fixture(3,1,{1,-2,-2})
check(positive, "..#", 2,3,0,0,0,false) -- all lit, clue still open

-- Every possible mark combination on a small board must reach 100% iff solved.
local marks = { ".", ".", ".", ".", ".", ".", ".", "." }
local function visit(i)
    if i > #marks then
        local state = table.concat(marks)
        local done, total = Akari.progress(p, state)
        assert(done <= total and ((done == total) == Akari.validMarks(p, state, true)))
        return
    end
    if p.clues[i] == -2 then
        for _, mark in ipairs({".", "#", "x"}) do marks[i] = mark; visit(i+1) end
    else visit(i+1) end
end
visit(1)
local board = Akari:new(p)
assert(board:beginStroke(1,1,"#") and board:finishStroke())
assert(board.stats.safeLit == 2 and board.stats.satisfied == 1)
assert(board:undoStroke() and board.stats.safeLit == 0 and board.stats.satisfied == 0)
assert(board:redoStroke() and board.stats.safeLit == 2 and board.stats.satisfied == 1)
assert(board:beginStroke(2,1,"#") and board:finishStroke())
assert(board.stats.safeLit == 0 and board.stats.conflicts == 2)
assert(board:undoStroke() and board.stats.safeLit == 2 and board.stats.conflicts == 0)
print("Akari rule-based progress passed")
