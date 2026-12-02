local bit = require("bit")
local Board = require("kobologicpuzzles/board")

local Shakashaka = setmetatable({ autoCross = false }, { __index = Board })
Shakashaka.__index = Shakashaka
local playable = -2

-- N/E/S/W bits for the white sides. Mark 1 starts at the black NW corner and runs clockwise.
local whiteSides = { ["."] = 15, x = 15, ["1"] = 6, ["2"] = 12, ["3"] = 9, ["4"] = 3 }
local corners = { {4, 2}, {8, 4}, {1, 8}, {2, 1} }

function Shakashaka.validPuzzle(puzzle)
    local width, height = puzzle.width, puzzle.height
    if type(width) ~= "number" or width < 1 or width > 50 or width ~= math.floor(width)
        or type(height) ~= "number" or height < 1 or height > 50 or height ~= math.floor(height)
        or type(puzzle.title) ~= "string" or type(puzzle.clues) ~= "table" or #puzzle.clues ~= width * height then return false end
    local white = false
    for _, clue in ipairs(puzzle.clues) do
        if type(clue) ~= "number" or clue < playable or clue > 4 or clue ~= math.floor(clue) then return false end
        white = white or clue == playable
    end
    return white
end

local function validCorner(parts)
    local mask = 0
    for part, pair in ipairs(corners) do
        local sides = parts[part]
        if bit.band(sides, pair[1]) ~= 0 then mask = mask + 2 ^ (2 * part - 2) end
        if bit.band(sides, pair[2]) ~= 0 then mask = mask + 2 ^ (2 * part - 1) end
    end
    if mask == 255 then return true end
    for start = 0, 7 do
        if bit.band(mask, bit.lshift(1, start)) ~= 0 and bit.band(mask, bit.lshift(1, (start + 7) % 8)) == 0 then
            local length = 1
            while bit.band(mask, bit.lshift(1, (start + length) % 8)) ~= 0 do length = length + 1 end
            if length ~= 2 and length ~= 4 then return false end
        end
    end
    return true
end

local function neighbors(width, height, index)
    local row, col = math.floor((index - 1) / width), (index - 1) % width
    local cells = {}
    if row > 0 then cells[#cells + 1] = index - width end
    if col + 1 < width then cells[#cells + 1] = index + 1 end
    if row + 1 < height then cells[#cells + 1] = index + width end
    if col > 0 then cells[#cells + 1] = index - 1 end
    return cells
end

local function counts(puzzle, cells, adjacent)
    local triangles, unknown = 0, 0
    for _, cell in ipairs(adjacent) do
        if puzzle.clues[cell] == playable then
            local mark = cells[cell]
            if mark == "." then unknown = unknown + 1
            elseif mark ~= "x" then triangles = triangles + 1 end
        end
    end
    return triangles, unknown
end

local function solved(puzzle, cells, numbered)
    for index, adjacent in pairs(numbered) do
        if counts(puzzle, cells, adjacent) ~= puzzle.clues[index] then return false end
    end
    local width, height = puzzle.width, puzzle.height
    local function sides(row, col)
        if row <= 0 or row > height or col <= 0 or col > width then return 0 end
        local index = (row - 1) * width + col
        return puzzle.clues[index] == playable and whiteSides[cells[index]] or 0
    end
    for row = 0, height do
        for col = 0, width do
            if not validCorner({sides(row, col), sides(row, col + 1), sides(row + 1, col + 1), sides(row + 1, col)}) then
                return false
            end
        end
    end
    return true
end

function Shakashaka:new(puzzle, marks)
    local board = self:newGrid(puzzle, marks)
    board.numbered, board.clueStates = {}, {}
    for index, clue in ipairs(puzzle.clues) do
        if clue >= 0 then board.numbered[index] = neighbors(board.width, board.height, index) end
    end
    for index in pairs(board.numbered) do board:updateClue(index) end
    return board
end

function Shakashaka.validMarks(puzzle, marks, completed)
    if type(marks) ~= "string" or #marks ~= #puzzle.clues or marks:find("[^.x1-4]") then return false end
    for index, clue in ipairs(puzzle.clues) do
        if clue ~= playable and marks:sub(index, index) ~= "." then return false end
    end
    if not completed then return true end
    local cells, numbered = {}, {}
    for index, clue in ipairs(puzzle.clues) do
        cells[index] = marks:sub(index, index)
        if clue >= 0 then numbered[index] = neighbors(puzzle.width, puzzle.height, index) end
    end
    return solved(puzzle, cells, numbered)
end

function Shakashaka.validSolution(puzzle, solution)
    if not Shakashaka.validMarks(puzzle, solution, true) then return false end
    for index, clue in ipairs(puzzle.clues) do
        if clue == playable and solution:sub(index, index) == "." then return false end
    end
    return true
end

function Shakashaka:isComplete()
    if self.completed == nil then self.completed = solved(self.puzzle, self.cells, self.numbered) end
    return self.completed
end

function Shakashaka:markCell(row, col, stroke)
    if self.puzzle.clues[(row - 1) * self.width + col] ~= playable then return false end
    return Board.markCell(self, row, col, stroke)
end

function Shakashaka:updateClue(index)
    local clue = self.puzzle.clues[index]
    local filled, unknown = counts(self.puzzle, self.cells, self.numbered[index])
    self.clueStates[index] = (filled > clue or filled + unknown < clue) and "conflict"
        or filled == clue and unknown == 0 and "satisfied" or "open"
end

function Shakashaka:refreshClues(changes)
    self.completed = nil
    for _, change in ipairs(changes) do
        for _, index in ipairs(neighbors(self.width, self.height, change.index)) do
            if self.numbered[index] then self:updateClue(index) end
        end
    end
end

function Shakashaka:checkSolution()
    local errors, remaining = 0, 0
    local first
    for index, mark in ipairs(self.cells) do
        local answer = self.solution:sub(index, index)
        if mark ~= "." and mark ~= answer then
            errors = errors + 1
            first = first or index
        elseif mark == "." and answer ~= "." and answer ~= "x" then remaining = remaining + 1 end
    end
    return errors, remaining, first and { index = first }
end

function Shakashaka.progress(puzzle, marks)
    local done, total = 0, 0
    for index, clue in ipairs(puzzle.clues) do
        if clue == playable then
            total = total + 1
            if marks and marks:sub(index, index) ~= "." and #marks > 0 then done = done + 1 end
        end
    end
    return done, total
end

return Shakashaka
