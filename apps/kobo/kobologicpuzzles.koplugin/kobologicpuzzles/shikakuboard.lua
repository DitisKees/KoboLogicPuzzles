local Shikaku = {}
Shikaku.__index = Shikaku

local function whole(value, first, last)
    return type(value) == "number" and value >= first and value <= last and value == math.floor(value)
end

function Shikaku.validPuzzle(puzzle)
    local width, height = puzzle.width, puzzle.height
    if not whole(width, 1, 50) or not whole(height, 1, 50) or type(puzzle.title) ~= "string"
        or type(puzzle.clues) ~= "table" or #puzzle.clues ~= width * height then return false end
    local sum = 0
    for _, clue in ipairs(puzzle.clues) do
        if not whole(clue, 0, width * height) then return false end
        sum = sum + clue
    end
    return sum == width * height
end

function Shikaku.rectangle(firstRow, firstCol, lastRow, lastCol)
    return {
        top = math.min(firstRow, lastRow), left = math.min(firstCol, lastCol),
        bottom = math.max(firstRow, lastRow), right = math.max(firstCol, lastCol),
    }
end

local function encode(rectangles)
    local pieces = {}
    for i, rect in ipairs(rectangles) do
        pieces[i] = string.format("%d,%d,%d,%d", rect.top - 1, rect.left - 1, rect.bottom - 1, rect.right - 1)
    end
    return table.concat(pieces, ";")
end

local function assess(puzzle, rect, owners, ignore, assign)
    local total, clue = 0, 0
    for row = rect.top, rect.bottom do
        for col = rect.left, rect.right do
            local cell = (row - 1) * puzzle.width + col
            if owners[cell] and owners[cell] ~= ignore then return end
            if puzzle.clues[cell] > 0 then total, clue = total + 1, puzzle.clues[cell] end
        end
    end
    if assign then
        for row = rect.top, rect.bottom do
            for col = rect.left, rect.right do owners[(row - 1) * puzzle.width + col] = rect end
        end
    end
    local area = (rect.bottom - rect.top + 1) * (rect.right - rect.left + 1)
    return total == 1 and clue == area, area
end

local function decode(puzzle, marks)
    if type(marks) ~= "string" or #marks > #puzzle.clues * 12 then return end
    local rectangles, owners = {}, {}
    local covered, correct, previous = 0, 0, 0
    for entry in marks:gmatch("[^;]+") do
        local top, left, bottom, right = entry:match("^(%d+),(%d+),(%d+),(%d+)$")
        top, left, bottom, right = tonumber(top), tonumber(left), tonumber(bottom), tonumber(right)
        if not whole(top, 0, puzzle.height - 1) or not whole(left, 0, puzzle.width - 1)
            or not whole(bottom, top, puzzle.height - 1) or not whole(right, left, puzzle.width - 1) then return end
        local cell = top * puzzle.width + left + 1
        if cell <= previous then return end
        previous = cell
        local rect = Shikaku.rectangle(top + 1, left + 1, bottom + 1, right + 1)
        local valid, area = assess(puzzle, rect, owners, nil, true)
        if area == nil then return end
        rect.valid = valid
        rectangles[#rectangles + 1] = rect
        covered = covered + area
        if valid then correct = correct + area end
    end
    if encode(rectangles) == marks then return rectangles, owners, covered, correct end
end

function Shikaku.validMarks(puzzle, marks, completed)
    local rectangles, _, _, correct = decode(puzzle, marks)
    return rectangles ~= nil and (not completed or correct == puzzle.width * puzzle.height)
end

function Shikaku.validSolution(puzzle, solution) return Shikaku.validMarks(puzzle, solution, true) end

function Shikaku:new(puzzle, marks)
    local rectangles, owners, covered, correct = decode(puzzle, marks or "")
    local cells = {}
    for index = 1, #puzzle.clues do cells[index] = "." end
    return setmetatable({ puzzle = puzzle, width = puzzle.width, height = puzzle.height, cells = cells,
        rows = {}, columns = {}, clueStates = {}, owners = owners, rectangles = rectangles,
        covered = covered, correct = correct, solution = puzzle.solution, undo = {}, redo = {} }, self)
end

function Shikaku:marks() return encode(self.rectangles) end
function Shikaku:isComplete() return self.correct == self.width * self.height end
function Shikaku:get(row, col)
    local owner = self.owners[(row - 1) * self.width + col]
    return owner and (owner.valid and "x" or "t") or "."
end

function Shikaku:evaluate(rect, previous)
    rect.valid, rect.area = assess(self.puzzle, rect, self.owners, previous)
    rect.overlap = rect.area == nil
    return rect
end

local function remember(history, rectangles)
    history[#history + 1] = rectangles
    if #history > 100 then table.remove(history, 1) end
end

function Shikaku:apply(rectangles)
    local before, owners, covered, correct = self.owners, {}, 0, 0
    for _, rect in ipairs(rectangles) do
        local valid, area = assess(self.puzzle, rect, owners, nil, true)
        covered = covered + area
        if valid then correct = correct + area end
    end
    self.rectangles, self.owners, self.covered, self.correct = rectangles, owners, covered, correct
    local changes = {}
    for index = 1, self.width * self.height do
        if before[index] ~= owners[index] then
            changes[#changes + 1] = { row = math.floor((index - 1) / self.width) + 1, column = (index - 1) % self.width + 1 }
        end
    end
    return changes
end

function Shikaku:edit(rect, previous)
    if rect and self:evaluate(rect, previous).overlap or not (rect or previous) then return end
    local rectangles = {}
    for _, existing in ipairs(self.rectangles) do
        if existing ~= previous then rectangles[#rectangles + 1] = existing end
    end
    if rect then rectangles[#rectangles + 1] = rect end
    table.sort(rectangles, function(a, b) return a.top < b.top or a.top == b.top and a.left < b.left end)
    if encode(rectangles) == self:marks() then return end
    remember(self.undo, self.rectangles)
    self.redo = {}
    return self:apply(rectangles)
end

function Shikaku:restoreCheckpoint(marks)
    if marks == self:marks() then return end
    local rectangles = decode(self.puzzle, marks)
    if not rectangles then return end
    remember(self.undo, self.rectangles)
    self.redo = {}
    return self:apply(rectangles)
end

function Shikaku:initialMarks() return "" end

local function replay(board, from, to)
    local rectangles = table.remove(from)
    if not rectangles then return end
    remember(to, board.rectangles)
    return board:apply(rectangles)
end

function Shikaku:undoStroke() return replay(self, self.undo, self.redo) end
function Shikaku:redoStroke() return replay(self, self.redo, self.undo) end

function Shikaku:checkSolution()
    local errors = 0
    local first
    local _, solution = decode(self.puzzle, self.solution)
    for _, rect in ipairs(self.rectangles) do
        local expected = solution[(rect.top - 1) * self.width + rect.left]
        if rect.top ~= expected.top or rect.left ~= expected.left or rect.bottom ~= expected.bottom or rect.right ~= expected.right then
            errors = errors + 1
            first = first or rect
        end
    end
    return errors, self.width * self.height - self.covered,
        first and { row = first.top, column = first.left, bottom = first.bottom, right = first.right }
end

function Shikaku.progress(puzzle, marks)
    local _, _, covered = decode(puzzle, marks)
    return covered or 0, puzzle.width * puzzle.height
end

return Shikaku
