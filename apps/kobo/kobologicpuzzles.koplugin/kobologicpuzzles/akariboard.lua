local Board = require("kobologicpuzzles/board")
local Akari = setmetatable({ autoCross = false }, { __index = Board })
Akari.__index = Akari
local white = -2

function Akari.validPuzzle(puzzle)
    local w, h = puzzle.width, puzzle.height
    if type(w) ~= "number" or w < 1 or w > 50 or w ~= math.floor(w)
        or type(h) ~= "number" or h < 1 or h > 50 or h ~= math.floor(h)
        or type(puzzle.title) ~= "string" or type(puzzle.clues) ~= "table" or #puzzle.clues ~= w * h then return false end
    local playable = false
    for _, value in ipairs(puzzle.clues) do
        if type(value) ~= "number" or value < white or value > 4 or value ~= math.floor(value) then return false end
        playable = playable or value == white
    end
    return playable
end

local function geometry(puzzle)
    local w, h = puzzle.width, puzzle.height
    local rows, cols, numbered = {}, {}, {}
    local function segments(start, length, step, output)
        local segment
        for offset = 0, length - 1 do
            local i = start + offset * step
            if puzzle.clues[i] == white then
                if not segment then segment = {} end
                segment[#segment + 1] = i
                output[i] = segment
            else segment = nil end
        end
    end
    for y = 0, h - 1 do segments(y * w + 1, w, 1, rows) end
    for x = 1, w do segments(x, h, w, cols) end
    for i, clue in ipairs(puzzle.clues) do
        if clue >= 0 then
            local adjacent = {}
            local function add(cell)
                if puzzle.clues[cell] == white then adjacent[#adjacent + 1] = cell end
            end
            if i > w then add(i - w) end
            if i <= w * (h - 1) then add(i + w) end
            if (i - 1) % w > 0 then add(i - 1) end
            if i % w ~= 0 then add(i + 1) end
            numbered[i] = adjacent
        end
    end
    return rows, cols, numbered
end

local function evaluate(puzzle, cells, rows, cols, numbered, states)
    local counts, complete = {}, true
    local stats = { white = 0, safeLit = 0, unlit = 0, numbered = 0, satisfied = 0, conflicts = 0 }
    local function count(segment)
        if counts[segment] ~= nil then return counts[segment] end
        local n = 0
        for _, i in ipairs(segment) do if cells[i] == "#" then n = n + 1 end end
        counts[segment] = n
        return n
    end
    -- Only lamps which see no other lamp contribute to progress. A valid
    -- lamp illuminates both of its segments, even if a different ray conflicts.
    local safeSegments = {}
    for i, clue in ipairs(puzzle.clues) do
        if clue == white and cells[i] == "#" and count(rows[i]) == 1 and count(cols[i]) == 1 then
            safeSegments[rows[i]], safeSegments[cols[i]] = true, true
        end
    end
    for i, clue in ipairs(puzzle.clues) do
        if clue == white then
            local horizontal, vertical = count(rows[i]), count(cols[i])
            local lit = horizontal + vertical > 0
            local conflict = cells[i] == "#" and (horizontal > 1 or vertical > 1)
            states[i] = conflict and "conflict" or lit and "lit" or "open"
            stats.white = stats.white + 1
            if safeSegments[rows[i]] or safeSegments[cols[i]] then stats.safeLit = stats.safeLit + 1 end
            if not lit then stats.unlit = stats.unlit + 1 end
            if conflict then stats.conflicts = stats.conflicts + 1 end
            complete = complete and lit and not conflict
        elseif clue >= 0 then
            local lamps, unknown = 0, 0
            for _, neighbor in ipairs(numbered[i]) do
                if cells[neighbor] == "#" then lamps = lamps + 1
                elseif cells[neighbor] == "." then unknown = unknown + 1 end
            end
            states[i] = (lamps > clue or lamps + unknown < clue) and "conflict"
                or lamps == clue and "satisfied" or "open"
            stats.numbered = stats.numbered + 1
            if states[i] == "satisfied" then stats.satisfied = stats.satisfied + 1 end
            if states[i] == "conflict" then stats.conflicts = stats.conflicts + 1 end
            complete = complete and lamps == clue
        end
    end
    return complete, stats
end

function Akari.validMarks(puzzle, marks, completed)
    if type(marks) ~= "string" or #marks ~= #puzzle.clues or marks:find("[^.#x]") then return false end
    local cells = {}
    for i, clue in ipairs(puzzle.clues) do
        cells[i] = marks:sub(i, i)
        if clue ~= white and cells[i] ~= "." then return false end
    end
    if not completed then return true end
    local rows, cols, numbered = geometry(puzzle)
    local complete = evaluate(puzzle, cells, rows, cols, numbered, {})
    return complete
end

function Akari.validSolution(puzzle, solution)
    if not Akari.validMarks(puzzle, solution, true) then return false end
    for i, clue in ipairs(puzzle.clues) do
        if clue == white and solution:sub(i, i) == "." then return false end
    end
    return true
end

function Akari:new(puzzle, marks)
    local board = self:newGrid(puzzle, marks)
    board.horizontal, board.vertical, board.numbered = geometry(puzzle)
    board.clueStates = {}
    board:refreshClues()
    return board
end

function Akari:refreshClues()
    self.completed, self.stats = evaluate(self.puzzle, self.cells, self.horizontal, self.vertical, self.numbered, self.clueStates)
end

function Akari:isComplete() return self.completed end

function Akari:markCell(row, col, stroke)
    if self.puzzle.clues[(row - 1) * self.width + col] ~= white then return false end
    return Board.markCell(self, row, col, stroke)
end

function Akari:cancelStroke()
    Board.cancelStroke(self)
    self:refreshClues()
end

function Akari:getOverviewMark(row, col)
    local i = (row - 1) * self.width + col
    return self.puzzle.clues[i] ~= white and "#" or self.cells[i] == "#" and "t"
        or self.clueStates[i] == "lit" and "x" or "."
end

function Akari.progress(puzzle, marks)
    local cells = {}
    for i = 1, #puzzle.clues do
        local mark = marks and marks:sub(i, i)
        cells[i] = mark and mark ~= "" and mark or "."
    end
    local rows, cols, numbered = geometry(puzzle)
    local _, stats = evaluate(puzzle, cells, rows, cols, numbered, {})
    return stats.safeLit + stats.satisfied, stats.white + stats.numbered
end
return Akari
