local Board = require("kobologicpuzzles/board")
local FillAPix = require("kobologicpuzzles/fillapixboard")

-- Compare the polynomial line deduction with all possible completions of
-- small lines, including impossible and ambiguous positions.
local function runs(line)
    local result = {}
    for run in line:gmatch("#+") do result[#result + 1] = #run end
    return table.concat(result, ",")
end
for n = 1, 6 do
    local groups = {}
    for bits = 0, 2^n - 1 do
        local chars = {}
        for i = 1, n do chars[i] = math.floor(bits / 2^(i - 1)) % 2 == 1 and "#" or "x" end
        local line = table.concat(chars)
        local key = runs(line)
        if not groups[key] then groups[key] = {} end
        table.insert(groups[key], line)
    end
    for marks = 0, 3^n - 1 do
        local line = {}
        for i = 1, n do
            local digit = math.floor(marks / 3^(i - 1)) % 3 + 1
            line[i] = ({"#", "x", "."})[digit]
        end
        for key, patterns in pairs(groups) do
            local clues, expected, count = {}, nil, 0
            for number in key:gmatch("%d+") do clues[#clues + 1] = tonumber(number) end
            for _, candidate in ipairs(patterns) do
                local compatible = true
                for i = 1, n do
                    if line[i] ~= "." and line[i] ~= candidate:sub(i, i) then compatible = false; break end
                end
                if compatible then count, expected = count + 1, candidate end
            end
            local result = Board.uniqueLine(line, clues)
            assert((result and table.concat(result) or nil) == (count == 1 and expected or nil))
        end
    end
end

local two = { width = 2, height = 2, rowClues = {{1},{1}}, columnClues = {{1},{1}} }
local nonogram = Board:new(two, nil, { nonogramAutoTrivial = "every_move" })
assert(nonogram:marks() == "....")
nonogram:beginStroke(1, 1, "x")
assert(#nonogram:finishStroke() == 4 and nonogram:marks() == "x##x" and nonogram:isComplete())
assert(nonogram:undoStroke() and nonogram:marks() == "x...")
assert(nonogram:undoStroke() and nonogram:marks() == "....")
assert(nonogram:redoStroke() and nonogram:marks() == "x...")
assert(nonogram:redoStroke() and nonogram:marks() == "x##x")
assert(Board:new(two, "x...", {}):marks() == "x...")
local tight = { width = 3, height = 2, rowClues = {{1,1},{1}}, columnClues = {{1},{1},{1}} }
assert(Board:new(tight, nil, {nonogramAutoTrivial = "every_move"}):marks() == "#x#x#x")
assert(Board:new(tight, nil, {}):marks() == "......")
assert(Board.trivialLineMode(true) == "every_move" and Board.trivialLineMode(false) == "off")
assert(Board.trivialLineMode("invalid") == "off")
assert(Board:new(tight, nil, {nonogramAutoTrivial = "start"}):marks() == "#x#x#x")
assert(Board:new(tight, nil, {nonogramAutoTrivial = "off"}):marks() == "......")
for _, mode in ipairs({ "off", "start", "every_move" }) do
    -- Reopening saved progress must never run the start pass.
    local resumed = Board:new(two, "x...", {nonogramAutoTrivial = mode})
    assert(resumed:marks() == "x..." and #resumed.undo == 0)
end
local start = Board:new(two, nil, {nonogramAutoTrivial = "start"})
start:beginStroke(1, 1, "x")
assert(#start:finishStroke() == 1 and start:marks() == "x...")
local off = Board:new(two, nil, {nonogramAutoTrivial = "off"})
off:beginStroke(1, 1, "x")
assert(#off:finishStroke() == 1 and off:marks() == "x...")
local restarted = Board:new(tight, "......", {nonogramAutoTrivial = "start"})
assert(restarted:marks() == "......")
assert(restarted:withAssists(restarted:restoreCheckpoint("......"), true))
assert(restarted:marks() == "#x#x#x")
assert(restarted:undoStroke() and restarted:marks() == "......")
-- The mode is not re-run by undo, redo or restoring a checkpoint.
assert(restarted:redoStroke() and restarted:marks() == "#x#x#x")
assert(restarted:restoreCheckpoint("......") and restarted:marks() == "......")

local function fill(width, height, numbered)
    local clues = {}
    for i = 1, width * height do clues[i] = numbered[i] or false end
    return {width = width, height = height, clues = clues}
end
local zeros = fill(3, 3, {[1] = 0})
assert(FillAPix:new(zeros, nil, {fillAutoMatched = true}):marks() == ".........")
local z = FillAPix:new(zeros, nil, {fillAutoZeros = true})
assert(z:marks() == "xx.xx....")
assert(z:undoStroke() and z:marks() == ".........")
assert(z:redoStroke() and z:marks() == "xx.xx....")
assert(FillAPix:new(zeros, "#........", {fillAutoZeros = true}):marks() == "#........")

for _, case in ipairs({
    {3,3,1,4,"##.##...."}, {3,3,2,6,"######..."}, {3,3,5,9,"#########"},
    {1,3,2,3,"###"}, {1,1,1,1,"#"},
}) do
    local p = fill(case[1], case[2], {[case[3]] = case[4]})
    assert(FillAPix:new(p, nil, {fillAutoMax = true}):marks() == case[5])
    assert(FillAPix:new(p, nil, {fillAutoZeros = true}):marks() == string.rep(".", case[1]*case[2]))
end
local max = fill(3, 3, {[5] = 9})
assert(FillAPix:new(max, "x........", {fillAutoMax = true}):marks() == "x........")
local matched = fill(3, 3, {[5] = 1})
local m = FillAPix:new(matched, nil, {fillAutoMatched = true})
m:beginStroke(2, 2, "#")
assert(#m:finishStroke() == 9 and m:marks() == "xxxx#xxxx" and m.clueStates[5] == "satisfied")
assert(m:undoStroke() and m:marks() == "....#...." and m.clueStates[5] == "matched")
assert(m:undoStroke() and m:marks() == ".........")
assert(m:redoStroke() and m:redoStroke() and m:marks() == "xxxx#xxxx")
assert(FillAPix:new(matched, "##.......", {fillAutoMatched = true}):marks() == "##.......")
-- An absolute corner fill satisfies an adjacent positive clue.
local mixed = fill(3, 3, {[1] = 4, [2] = 4})
assert(FillAPix:new(mixed, nil, {fillAutoMax = true, fillAutoMatched = true}):marks() == "##x##x...")
assert(FillAPix:new(mixed, nil, {fillAutoMax = true}):marks() == "##.##....")
print("Automatic grid assist tests passed")
