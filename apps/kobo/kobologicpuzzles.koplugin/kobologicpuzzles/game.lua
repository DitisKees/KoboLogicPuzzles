local Puzzle = require("kobologicpuzzles/puzzle")
local Display = require("kobologicpuzzles/displayprofile")
local Palette = require("kobologicpuzzles/palette")
local Drawing = require("kobologicpuzzles/drawing")
local Refresh = require("kobologicpuzzles/refreshpolicy")
local BB = require("ffi/blitbuffer")
local ButtonDialog = require("ui/widget/buttondialog")
local ConfirmBox = require("ui/widget/confirmbox")
local Device = require("device")
local Font = require("ui/font")
local Geom = require("ui/geometry")
local GestureRange = require("ui/gesturerange")
local InfoMessage = require("ui/widget/infomessage")
local InputContainer = require("ui/widget/container/inputcontainer")
local RenderText = require("ui/rendertext")
local time = require("ui/time")
local UIManager = require("ui/uimanager")
local Viewport = require("kobologicpuzzles/viewport")
local Widget = require("ui/widget/widget")

local screen = Device.screen
local Game = InputContainer:extend{ modal = true, covers_fullscreen = true, disable_double_tap = true }
local CluePanel = Widget:extend{ not_focusable = true }
local marks = { fill = "#", cross = "x", clear = "." }
local cycle = { ["."] = "#", ["#"] = "x", x = "." }
local labels = { fill = "Fill", cross = "Cross", clear = "Clear", cycle = "Cycle", pan = "Pan",
    undo = "Undo", redo = "Redo", minus = "−", plus = "+", clues = "Clues",
    checkpoint = "Checkpoint", check = "Check", library = "Library", restart = "Restart" }

local function rectangle(x, y, w, h) return Geom:new{ x = x, y = y, w = w, h = h } end
local function contains(rect, x, y)
    return x >= rect.x and y >= rect.y and x < rect.x + rect.w and y < rect.y + rect.h
end

local function text(bb, value, face, region, color, leading, strike)
    local size = RenderText:sizeUtf8Text(0, false, face, value, true)
    if size.x > region.w then
        value = RenderText:truncateTextByWidth(value, face, region.w, true)
        size = RenderText:sizeUtf8Text(0, false, face, value, true)
    end
    local x = region.x + (leading and 0 or math.max(0, math.floor((region.w - size.x) / 2)))
    local baseline = region.y + math.floor((region.h + size.y_top - size.y_bottom) / 2)
    RenderText:renderUtf8Text(bb, x, baseline, face, value, true, false, color, region.w)
    if strike then
        Drawing.rect(bb, x, region.y + math.floor(region.h / 2), size.x, 2, color)
    end
end
Game.paintText = text

-- Nonogram clues are drawn in slots that need not have the same dimensions
-- as the grid cells. Leave whitespace even between the widest adjacent clues.
local function fitClueFace(lines, width, height)
    local labels = { ["0"] = true, ["…"] = true }
    for _, line in ipairs(lines) do
        for _, clue in ipairs(line) do labels[tostring(clue)] = true end
    end
    local maxWidth = math.max(1, width - math.max(2, math.ceil(width / 5)))
    local maxHeight = math.max(1, height - math.max(2, math.ceil(height / 5)))
    for fontSize = 16, 1, -1 do
        local face = Font:getFace("cfont", fontSize)
        local fits = true
        for label in pairs(labels) do
            local size = RenderText:sizeUtf8Text(0, false, face, label, true)
            if size.x > maxWidth or size.y_top + size.y_bottom > maxHeight then
                fits = false
                break
            end
        end
        if fits or fontSize == 1 then return face end
    end
end

local function paintBulb(bb, region, color)
    local unit = math.max(1, math.floor(region.h / 14))
    local x = region.x + math.floor(region.w / 2)
    local y = region.y + math.floor(region.h / 2) - unit
    bb:paintCircle(x, y, 3 * unit, color, unit)
    bb:paintRect(x - 2 * unit, y + 3 * unit, 4 * unit, unit, color)
    bb:paintRect(x - unit, y + 5 * unit, 2 * unit, unit, color)
end

function CluePanel:init()
    self.lineHeight = screen:scaleBySize(23)
    self.slotWidth = screen:scaleBySize(33)
    self.slots = math.max(1, math.floor(self.width / self.slotWidth))
    local lineCount = #self.lines - 1
    for _, line in ipairs(self.lines) do
        lineCount = lineCount + 1 + math.ceil(math.max(1, #line.clues) / self.slots)
        if line.status.impossible then lineCount = lineCount + 1 end
    end
    self.dimen = rectangle(0, 0, self.width, lineCount * self.lineHeight)
end

function CluePanel:paintTo(bb, x, y)
    local height = self.lineHeight
    for _, line in ipairs(self.lines) do
        text(bb, line.label, self.face, rectangle(x, y, self.width, height), BB.COLOR_BLACK, true)
        y = y + height
        local count = math.max(1, #line.clues)
        for i = 1, count do
            local column, row = (i - 1) % self.slots, math.floor((i - 1) / self.slots)
            local done = line.status.complete or line.status[i]
            local region = rectangle(x + column * self.slotWidth, y + row * height, self.slotWidth, height)
            text(bb, tostring(line.clues[i] or 0), self.face, region,
                done and BB.COLOR_GRAY_6 or BB.COLOR_BLACK, true, done)
        end
        y = y + math.ceil(count / self.slots) * height
        if line.status.impossible then
            text(bb, "Marks conflict with these clues.", self.face, rectangle(x, y, self.width, height),
                BB.COLOR_BLACK, true)
            y = y + height
        end
        y = y + height
    end
end

function Game:init()
    self.mode = self.defaultMode or "fill"
    self.row = math.max(1, math.floor(tonumber(self.record.row) or 1))
    self.column = math.max(1, math.floor(tonumber(self.record.column) or 1))
    self.zoom = math.max(Viewport.minZoom, math.min(Viewport.maxZoom,
        math.floor(tonumber(self.record.zoom) or Viewport.defaultZoom)))
    self.wasComplete = self.board:isComplete()
    self.pendingSave = #self.board.undo > 0
    self.key_events = { Close = { { "Back" }, { "Esc" } } }
    self:resize()
    self:ensureDisplay()
    self.savedRow, self.savedColumn, self.savedZoom = self.row, self.column, self.zoom
end

function Game:onShow()
    if not self.record.marks and not self.pendingSave then self.unstartedMarks = self.board:marks() end
    self:scheduleAutosave()
end

function Game:makeLayout(w, h)
    return Viewport:new(w, h, self.board.puzzle, self.zoom, self.store.settings.clueLimit, self.showGridNumbers,
        self.leftReveal, self.topReveal)
end

function Game:resize()
    self:freeBuffers()
    local w, h = screen:getWidth(), screen:getHeight()
    local layout = self:makeLayout(w, h)
    self.layout = layout
    self.leftReveal, self.topReveal = layout.leftReveal, layout.topReveal
    self.row, self.column = layout:origin(self.row, self.column)
    self.dimen = rectangle(0, 0, w, h)
    self.ges_events = {}
    local gestures = { Tap = "tap", Hold = "hold", Pan = "pan", PanRelease = "pan_release",
        Swipe = "swipe", MultiSwipe = "multiswipe", TwoFingerPan = "two_finger_pan",
        TwoFingerPanRelease = "two_finger_pan_release", TwoFingerSwipe = "two_finger_swipe",
        TwoFingerHoldPan = "two_finger_hold_pan", TwoFingerHoldPanRelease = "two_finger_hold_pan_release",
        InwardPan = "inward_pan", OutwardPan = "outward_pan",
        Pinch = "pinch", Spread = "spread", Rotate = "rotate", TwoFingerTap = "two_finger_tap" }
    for event, gesture in pairs(gestures) do
        self.ges_events[event] = { GestureRange:new{ ges = gesture, range = self.dimen } }
    end
    self.titleFace = Font:getFace("tfont", 21)
    self.buttonFace = Font:getFace("cfont", 17)
    self.clueFace = Font:getFace("cfont", 16)
    local sample = self.clueSample or self.board.clueStates and "0"
        or (math.max(layout.puzzle.width, layout.puzzle.height) == 100 and "100" or "00")
    local sampleWidth = RenderText:sizeUtf8Text(0, false, self.clueFace, sample, true).x
    local gridFontSize = math.max(5, math.min(16, math.floor(16 * (layout.cell - 2) / sampleWidth)))
    self.gridClueFace = Font:getFace("cfont", gridFontSize)
    if layout.leftSlots > 0 then
        self.rowClueFace = fitClueFace(layout.puzzle.rowClues, layout.step, layout.cell)
    end
    if layout.topSlots > 0 then
        self.columnClueFace = fitClueFace(layout.puzzle.columnClues, layout.cell, layout.step)
    end
    if layout.numberGutter > 0 then self.gridNumberFace = Font:getFace("cfont", math.min(12, gridFontSize)) end
    self.markFace = self.zoom < 1 and self.gridClueFace or self.buttonFace
    self.buttons = {}
    local pad, button = layout.pad, layout.button
    self.buttons.library = rectangle(pad, pad, 2 * button, button)
    local checkpointWidth = math.floor(3.5 * button)
    self.buttons.checkpoint = rectangle(math.floor((w - checkpointWidth) / 2), pad, checkpointWidth, button)
    self.buttons.overview = rectangle(w - pad - 3 * button, pad, 3 * button, button)
    if Device:hasFrontlight() then
        local left = self.buttons.library.x + self.buttons.library.w + pad
        local width = math.min(button, self.buttons.checkpoint.x - left)
        self.buttons.frontlight = rectangle(left, pad, width, button)
    end
    local function row(actions, y)
        local step = (w - pad) / #actions
        for i, action in ipairs(actions) do
            local x = math.floor((i - 1) * step) + pad
            self.buttons[action] = rectangle(x, y, math.floor(i * step) - x, button)
        end
    end
    row(self.buttonRows and self.buttonRows[1] or { "fill", "cross", "clear", "cycle", "pan", "restart" }, layout.footerY)
    row(self.buttonRows and self.buttonRows[2] or { "undo", "redo", "minus", "plus", "clues", "check" },
        layout.footerY + button + pad)
end

function Game:buttonLabel(action)
    if action == "overview" then return self.overview and "Grid" or "Overview" end
    if action == "frontlight" then return nil end -- icon-only
    return assert((self.buttonLabels and self.buttonLabels[action]) or labels[action],
        "Missing board button label: " .. action)
end

function Game:buttonDisabled(action)
    return (action == "undo" and #self.board.undo == 0)
        or (action == "redo" and #self.board.redo == 0)
        or (action == "minus" and self.zoom == Viewport.minZoom)
        or (action == "plus" and self.zoom == Viewport.maxZoom)
end

function Game:paintButtons(bb, frame, full)
    for action, region in pairs(self.buttons) do
        local active = self.mode == action or (action == "overview" and self.overview)
        local disabled = self:buttonDisabled(action)
        local state = active and "active" or disabled and "disabled" or "enabled"
        if full or frame.buttons[action] ~= state then
            local accent = active and self.display.color
            local color = active and not accent and BB.COLOR_WHITE or (disabled and BB.COLOR_GRAY_7 or BB.COLOR_BLACK)
            Drawing.rect(bb, region.x, region.y, region.w, region.h,
                accent and self.palette.selectionFill or active and BB.COLOR_BLACK or BB.COLOR_WHITE)
            Drawing.border(bb, region.x, region.y, region.w, region.h, accent and 2 or 1,
                accent and self.palette.selection or disabled and BB.COLOR_LIGHT_GRAY or BB.COLOR_BLACK)
            if action == "frontlight" then
                paintBulb(bb, region, color)
            else
                local label = self:buttonLabel(action)
                text(bb, label, self.buttonFace, region, color)
            end
            frame.buttons[action] = state
            if not full then UIManager:setDirty(nil, "ui", region:copy()) end
        end
    end
end

function Game.clueLabel(clues, index, slots, ellipsis, shift, blankEmpty)
    shift = shift or 0
    if #clues == 0 then return not blankEmpty and index == slots and "0" or nil end
    if index == 1 and ellipsis and #clues > slots + shift and (shift == 0 or slots > 2) then return "…" end
    if shift > 0 and index == slots and (slots > 2 or #clues <= shift) then return "…" end
    local clue = #clues + index - slots - shift
    local value = clues[clue]
    return value and tostring(value), clue
end

local function paintClue(bb, face, region, clues, slot, slots, ellipsis, status, shift, palette, blankEmpty)
    local label, clue = Game.clueLabel(clues, slot, slots, ellipsis, shift, blankEmpty)
    if label then
        local done = status.complete or status[clue]
        if done and palette.regionColors then
            Drawing.rect(bb,region.x+1,region.y+1,region.w-2,region.h-2,palette.satisfiedFill)
        end
        text(bb, label, face, region, done and BB.COLOR_GRAY_6 or BB.COLOR_BLACK, false, done)
    end
end

function Game:freeBuffers()
    if self.buffers then
        for _, buffer in pairs(self.buffers) do buffer:free() end
        self.buffers = nil
    end
    self.frame = nil
end

function Game:ensureDisplay()
    local display = Display.resolve(self.store.settings.displayProfile)
    if not self.display or self.display.key ~= display.key then
        self:freeBuffers()
        self.palette = Palette.get(display)
        self.dithered = Refresh.dither(display)
    end
    self.display = display
end

function Game:requestRefresh(mode, region)
    local display = Display.resolve(self.store.settings.displayProfile)
    UIManager:setDirty(self, Refresh.mode(display, mode), region, Refresh.dither(display))
end

function Game:onColorRenderingUpdate()
    self:ensureDisplay()
    self:requestRefresh("full")
end

function Game:makeBuffers()
    local l = self.layout
    local buffers = {
        screen = Drawing.new(l.width, l.height, self.display),
        cross = Drawing.new(l.cell, l.cell, self.display),
    }
    if l.leftSlots > 0 then buffers.rowClues = Drawing.new(l.gridX - l.pad, l.cell, self.display) end
    if l.topSlots > 0 then buffers.columnClues = Drawing.new(l.cell, l.gridY - l.headerY, self.display) end
    buffers.cross:fill(BB.COLOR_WHITE)
    text(buffers.cross, "×", self.markFace, rectangle(0, 0, l.cell, l.cell), BB.COLOR_GRAY_5)
    self.buffers = buffers
end

function Game:paintRowClues(bb, row, y)
    local l, board, strip = self.layout, self.board, self.buffers.rowClues
    local status = board.rows[row]
    if self.display.color then
        strip:fill(BB.COLOR_WHITE)
        if row==self.selectedRow then Drawing.rect(strip,0,0,strip:getWidth(),strip:getHeight(),self.palette.selectionFill) end
    else strip:fill(row==self.selectedRow and BB.COLOR_GRAY_D or BB.COLOR_WHITE) end
    for slot = 1, l.leftSlots do
        paintClue(strip, self.rowClueFace, rectangle((slot - 1) * l.step, 0, l.step, l.cell),
            board.puzzle.rowClues[row], slot, l.leftSlots, l.leftEllipsis, status, l.leftShift, self.palette, self.blankEmptyClues)
    end
    if status.impossible then Drawing.rect(strip, strip:getWidth() - 4, 2, 3, l.cell - 4, self.palette.conflict) end
    bb:blitFrom(strip, l.pad, y)
end

function Game:paintColumnClues(bb, column, x)
    local l, board, strip = self.layout, self.board, self.buffers.columnClues
    local status = board.columns[column]
    if self.display.color then
        strip:fill(BB.COLOR_WHITE)
        if column==self.selectedColumn then Drawing.rect(strip,0,0,strip:getWidth(),strip:getHeight(),self.palette.selectionFill) end
    else strip:fill(column==self.selectedColumn and BB.COLOR_GRAY_D or BB.COLOR_WHITE) end
    for slot = 1, l.topSlots do
        paintClue(strip, self.columnClueFace, rectangle(0, (slot - 1) * l.step, l.cell, l.step),
            board.puzzle.columnClues[column], slot, l.topSlots, l.topEllipsis, status, l.topShift, self.palette, self.blankEmptyClues)
    end
    if status.impossible then Drawing.rect(strip, 2, strip:getHeight() - 4, l.cell - 4, 3, self.palette.conflict) end
    bb:blitFrom(strip, x, l.headerY)
end

local function horizontalLine(bb, x, y, width, major)
    bb:paintRect(x, y, width, major and 2 or 1, major and BB.COLOR_BLACK or BB.COLOR_GRAY_9)
end

local function verticalLine(bb, x, y, height, major)
    bb:paintRect(x, y, major and 2 or 1, height, major and BB.COLOR_BLACK or BB.COLOR_GRAY_9)
end

local function isMajorLine(offset, first, count)
    return offset == 0 or offset == count or (first + offset - 1) % 5 == 0
end

function Game:paintCell(bb, mark, r, c, full)
    local l = self.layout
    local x, y, cell = l.gridX + c * l.cell, l.gridY + r * l.cell, l.cell
    if mark == "x" then
        bb:blitFrom(self.buffers.cross, x, y)
    else
        if not full then bb:paintRect(x, y, cell, cell, BB.COLOR_WHITE) end
        if mark == "#" then bb:paintRect(x + 2, y + 2, cell - 3, cell - 3, BB.COLOR_BLACK) end
    end
    if not full then
        -- The leading grid lines belong to this cell and are erased with its mark.
        horizontalLine(bb, x, y, cell, isMajorLine(r, self.row, l.rows))
        verticalLine(bb, x, y, cell, isMajorLine(c, self.column, l.columns))
    end
end

function Game:paintGridNumbers(bb)
    local l = self.layout
    local cell, gutter = l.cell, l.numberGutter
    local right, bottom = l.gridX + l.columns * cell, l.gridY + l.rows * cell
    for r = 0, l.rows - 1 do
        local row = self.row + r
        if row % 5 == 0 then
            text(bb, tostring(row), self.gridNumberFace, rectangle(right + 2, l.gridY + r * cell, gutter - 1, cell),
                BB.COLOR_GRAY_5)
        end
    end
    for c = 0, l.columns - 1 do
        local column = self.column + c
        if column % 5 == 0 then
            text(bb, tostring(column), self.gridNumberFace, rectangle(l.gridX + c * cell, bottom + 2, cell, gutter - 1),
                BB.COLOR_GRAY_5)
        end
    end
end

function Game:paintGrid(bb, frame, full)
    local l, board = self.layout, self.board
    local gridX, gridY, cell = l.gridX, l.gridY, l.cell
    local clueStates = board.clueStates
    local firstRow, lastRow, firstColumn, lastColumn
    for r = 0, l.rows - 1 do
        local row = self.row + r
        if l.leftSlots > 0 and (full or frame.rows[row] ~= board.rows[row]
            or (row == frame.selectedRow) ~= (row == self.selectedRow)) then
            self:paintRowClues(bb, row, gridY + r * cell)
            frame.rows[row] = board.rows[row]
            firstRow, lastRow = firstRow or r, r
        end
        for c = 0, l.columns - 1 do
            local index = (row - 1) * board.width + self.column + c
            local mark = board.cells[index]
            local clueState = clueStates and clueStates[index]
            if full or frame.cells[index] ~= mark or (clueStates and frame.clueStates[index] ~= clueState) then
                self:paintCell(bb, mark, r, c, full, index, clueState)
                frame.cells[index] = mark
                if clueStates then frame.clueStates[index] = clueState end
            end
        end
    end
    for c = 0, l.columns - 1 do
        local column = self.column + c
        if l.topSlots > 0 and (full or frame.columns[column] ~= board.columns[column]
            or (column == frame.selectedColumn) ~= (column == self.selectedColumn)) then
            self:paintColumnClues(bb, column, gridX + c * cell)
            frame.columns[column] = board.columns[column]
            firstColumn, lastColumn = firstColumn or c, c
        end
    end
    frame.selectedRow, frame.selectedColumn = self.selectedRow, self.selectedColumn
    if full then
        for r = 0, l.rows do
            horizontalLine(bb, gridX, gridY + r * cell, l.columns * cell + 1, isMajorLine(r, self.row, l.rows))
        end
        for c = 0, l.columns do
            verticalLine(bb, gridX + c * cell, gridY, l.rows * cell + 1, isMajorLine(c, self.column, l.columns))
        end
        if l.numberGutter > 0 then self:paintGridNumbers(bb) end
    else
        if firstRow then
            UIManager:setDirty(nil, "ui", rectangle(l.pad, gridY + firstRow * cell, gridX - l.pad,
                (lastRow - firstRow + 1) * cell))
        end
        if firstColumn then
            UIManager:setDirty(nil, "ui", rectangle(gridX + firstColumn * cell, l.headerY,
                (lastColumn - firstColumn + 1) * cell, gridY - l.headerY))
        end
    end
end

function Game:paintOverview(bb)
    local l, board = self.layout, self.board
    local x, y, cell = l:overview()
    local function edge(index) return math.floor(index * cell) end
    for row = 1, board.height do
        local top, bottom = edge(row - 1), edge(row)
        if bottom > top then
            for column = 1, board.width do
                local mark = board.getOverviewMark and board:getOverviewMark(row, column) or board:get(row, column)
                local left, right = edge(column - 1), edge(column)
                if mark ~= "." and right > left then
                    bb:paintRect(x + left, y + top, right - left, bottom - top,
                        mark == "#" and BB.COLOR_BLACK or mark == "t" and BB.COLOR_GRAY_5 or BB.COLOR_LIGHT_GRAY)
                end
            end
        end
    end
    self:paintOverviewFrame(bb, x, y, cell)
end

function Game:paintOverviewFrame(bb, x, y, cell)
    local l, board = self.layout, self.board
    local function edge(index) return math.floor(index * cell) end
    bb:paintBorder(x, y, math.max(1, edge(board.width)), math.max(1, edge(board.height)), 1, BB.COLOR_BLACK)
    local left, top = edge(self.column - 1), edge(self.row - 1)
    local width = math.max(1, edge(self.column + l.columns - 1) - left)
    local height = math.max(1, edge(self.row + l.rows - 1) - top)
    if width >= 8 and height >= 8 then bb:paintBorder(x + left, y + top, width, height, 4, BB.COLOR_WHITE) end
    bb:paintBorder(x + left, y + top, width, height, math.min(2, width, height), BB.COLOR_BLACK)
end

function Game:statusText()
    local l = self.layout
    return self.overview and "Tap the overview to jump to a location" or string.format(
        "Rows %d–%d of %d   ·   Columns %d–%d of %d", self.row, self.row + l.rows - 1, self.board.height,
        self.column, self.column + l.columns - 1, self.board.width)
end

function Game:paintStatus(bb, frame, region, full)
    local status = self:statusText()
    if full or status ~= frame.status then
        if not full then bb:paintRect(region.x, region.y, region.w, region.h, BB.COLOR_WHITE) end
        text(bb, status, self.clueFace, region, BB.COLOR_BLACK)
        frame.status = status
        if not full then UIManager:setDirty(nil, "ui", region) end
    end
end

function Game:paintTo(bb)
    self:ensureDisplay()
    local l = self.layout
    if not self.buffers then self:makeBuffers() end
    local canvas, frame = self.buffers.screen, self.frame
    if canvas:getInverse() ~= bb:getInverse() then
        canvas:setInverse(bb:getInverse())
        frame = nil
    end
    local complete = self.board:isComplete()
    local full = self.overview or not frame or frame.overview
        or frame.row ~= self.row or frame.column ~= self.column or frame.complete ~= complete
    if full then
        frame = {
            row = self.row, column = self.column, overview = self.overview, complete = complete,
            cells = {}, rows = {}, columns = {}, clueStates = self.board.clueStates and {} or nil, buttons = {},
        }
        self.frame = frame
        canvas:fill(BB.COLOR_WHITE)
        local title = Puzzle.title(self.board.puzzle, self.store.settings.titleLanguage)
        if complete then title = title .. "  ·  Solved" end
        text(canvas, title, self.titleFace, rectangle(l.pad, l.pad + l.button, l.width - 2 * l.pad, l.title),
            BB.COLOR_BLACK, true)
    end
    self:paintStatus(canvas, frame, rectangle(l.pad, l.footerY - l.status, l.width - 2 * l.pad, l.status), full)
    self:paintButtons(canvas, frame, full)
    if self.overview then self:paintOverview(canvas) else self:paintGrid(canvas, frame, full) end
    -- KOReader may repaint after dismissing a dialog. Copy the whole background so
    -- cached cells also replace pixels that were covered by an overlay.
    bb:blitFrom(canvas)
    self:paintCheckTarget(bb)
end

function Game:showClues(row, column)
    local lines = {}
    local function addLine(label, clues, status)
        lines[#lines + 1] = { label = label, clues = clues, status = status }
    end
    if row then addLine("Row " .. row, self.board.puzzle.rowClues[row], self.board.rows[row]) end
    if column then addLine("Column " .. column, self.board.puzzle.columnClues[column], self.board.columns[column]) end
    local dialog
    dialog = ButtonDialog:new{
        modal = true,
        width_factor = 0.72,
        buttons = {{ { text = "Close", callback = function() UIManager:close(dialog) end } }},
    }
    dialog:addWidget(CluePanel:new{ lines = lines, face = self.clueFace, width = dialog:getAddedWidgetAvailableWidth() })
    UIManager:show(dialog)
end

function Game:showCheckpoint()
    local checkpoint = self.store.records[self.board.puzzle.id].checkpoint
    local dialog
    dialog = ButtonDialog:new{
        title = "Puzzle checkpoint",
        modal = true,
        buttons = {
            {{ text = checkpoint and "Replace checkpoint" or "Save checkpoint", callback = function()
                UIManager:close(dialog)
                if not self:canPlay() then return end
                local ok, err = self.store:saveCheckpoint(self.board)
                UIManager:show(InfoMessage:new{ text = ok and "Checkpoint saved."
                    or ("Could not save the checkpoint.\n" .. tostring(err)) })
            end }},
            {{ text = "Restore checkpoint", enabled = checkpoint ~= nil, callback = function()
                UIManager:close(dialog)
                if not self:canPlay() then return end
                self:changed(self.board:restoreCheckpoint(checkpoint), true)
            end }},
            {{ text = "Cancel", callback = function() UIManager:close(dialog) end }},
        },
    }
    UIManager:show(dialog)
end

function Game:showCheckResult(message, firstError)
    if not firstError then
        UIManager:show(InfoMessage:new{ text = message })
        return
    end
    local dialog
    dialog = ButtonDialog:new{
        title = message,
        modal = true,
        buttons = {{
            { text = "Close", callback = function() UIManager:close(dialog) end },
            { text = "Show error", callback = function()
                UIManager:close(dialog)
                self.checkTarget = firstError
                local x1, y1, x2, y2 = self:moveBounds(firstError)
                self:revealPosition((x1 + x2) / 2, (y1 + y2) / 2)
            end },
        }},
    }
    UIManager:show(dialog)
end

function Game:checkSolution()
    if not self.board.solution then return self.fetchSolution(self) end
    local errors, remaining, firstError = self.board:checkSolution()
    local message
    if errors == 1 then message = "1 marked cell disagrees with the solution."
    elseif errors > 1 then message = string.format("%d marked cells disagree with the solution.", errors)
    elseif remaining > 0 then message = "No mistakes so far."
    else message = "Your grid matches the solution." end
    self:showCheckResult(message, firstError)
end

function Game:viewChanged()
    return self.row ~= self.savedRow or self.column ~= self.savedColumn or self.zoom ~= self.savedZoom
end

function Game:scheduleAutosave()
    if self.suspended or self.autosaveTask then return end
    if not self.pendingSave and not self:viewChanged() then
        self.autosaveAt = nil
        return
    end
    self.autosaveAt = self.autosaveAt or time.now() + time.s(60 * self.store.settings.autosaveMinutes)
    self.autosaveTask = function()
        self.autosaveTask = nil
        if self.motion then
            -- Cells painted during a drag are provisional until the gesture ends.
            self.autosaveAt = time.now() + time.s(1)
        else
            self.autosaveAt = nil
            self:save()
        end
        self:scheduleAutosave()
    end
    UIManager:schedule(self.autosaveAt, self.autosaveTask)
end

function Game:cancelAutosave()
    if self.autosaveTask then
        UIManager:unschedule(self.autosaveTask)
        self.autosaveTask = nil
    end
end

function Game:save()
    local previousMarks = self.store.records[self.board.puzzle.id].marks or self.unstartedMarks
    local marksChanged = self.pendingSave and self.board:marks() ~= previousMarks
    if not marksChanged and not self:viewChanged() then
        self.pendingSave, self.reportedSaveError = nil, nil
        return true
    end
    local ok, err = self.store:saveGame(self.board, self, marksChanged)
    if ok then
        self.savedRow, self.savedColumn, self.savedZoom = self.row, self.column, self.zoom
        if marksChanged then self.unstartedMarks = nil end
        self.pendingSave, self.reportedSaveError = nil, nil
    elseif not self.suspended and not self.reportedSaveError then
        self.reportedSaveError = true
        UIManager:show(InfoMessage:new{ text = "Progress could not be saved.\n" .. tostring(err) })
    end
    return ok
end

-- Reuse the same gesture finalization and save path as closing the board.
-- Suppress solved/save dialogs while flushing; the caller reports the result.
function Game:flushForBattery()
    local suspended = self.suspended
    self.suspended = true
    self:cancelAutosave()
    self:finishCycleTap()
    self:finishMotion()
    self.touchStart = nil
    local saved = self:save()
    self.suspended = suspended
    if not suspended and not Device.screen_saver_mode then
        self.frame = nil
        self:requestRefresh("ui")
    end
    if not saved then self:scheduleAutosave() end
    return saved
end

function Game:changed(changes, refreshAll)
    if not changes then return end
    refreshAll = refreshAll or self.checkTarget ~= nil
    self.checkTarget = nil
    self.pendingSave = true
    local complete = self.board:isComplete()
    if self.suspended then
        self.wasComplete = complete
        return
    end
    self:scheduleAutosave()
    if refreshAll or self.overview or complete ~= self.wasComplete then
        self.frame = nil
        self:requestRefresh("ui")
    else
        self:refreshStroke(changes)
    end
    if complete and not self.wasComplete then
        UIManager:show(InfoMessage:new{ text = "Puzzle solved", timeout = 2 })
    end
    self.wasComplete = complete
end

function Game:refreshStroke(changes)
    local l, frame, board = self.layout, self.frame, self.board
    local lastVisibleRow, lastVisibleColumn = self.row + l.rows - 1, self.column + l.columns - 1
    local minRow, maxRow, minColumn, maxColumn = lastVisibleRow + 1, 0, lastVisibleColumn + 1, 0
    local radius = board.clueStates and 1 or 0
    local cluesChanged = false
    for _, change in ipairs(changes) do
        local rowVisible = change.row + radius >= self.row and change.row - radius <= lastVisibleRow
        local columnVisible = change.column + radius >= self.column and change.column - radius <= lastVisibleColumn
        if rowVisible and columnVisible then
            minRow, maxRow = math.min(minRow, change.row - radius), math.max(maxRow, change.row + radius)
            minColumn, maxColumn = math.min(minColumn, change.column - radius), math.max(maxColumn, change.column + radius)
        elseif frame then
            cluesChanged = cluesChanged or (rowVisible and frame.rows[change.row] ~= board.rows[change.row])
                or (columnVisible and frame.columns[change.column] ~= board.columns[change.column])
        end
    end
    if minRow <= maxRow then
        -- Refresh the committed cells even if a fast drag preview already painted them.
        self:preview(minRow, minColumn, maxRow, maxColumn, "ui")
    elseif not frame or cluesChanged or (frame.buttons.undo == "disabled") ~= (#board.undo == 0)
        or (frame.buttons.redo == "disabled") ~= (#board.redo == 0) then
        self:requestRefresh()
    end
end

-- Only explicit panning reveals hidden clues. Normal navigation and saved
-- view coordinates continue to use positive puzzle cell indices.
function Game:applyClueReveal(left, top)
    local l = self.layout
    left = math.max(0, math.min(l.maxLeftReveal or 0, left))
    top = math.max(0, math.min(l.maxTopReveal or 0, top))
    if left == (l.leftReveal or 0) and top == (l.topReveal or 0) then return false end
    self.leftReveal, self.topReveal = left, top
    local nextLayout = self:makeLayout(l.width, l.height)
    self.layout = nextLayout
    self.leftReveal, self.topReveal = nextLayout.leftReveal, nextLayout.topReveal
    if nextLayout.leftSlots ~= l.leftSlots or nextLayout.topSlots ~= l.topSlots then
        self:freeBuffers()
    else
        self.frame = nil
    end
    return true
end

function Game:moveViewport(row, column)
    self:applyClueReveal(0, 0)
    self.row, self.column = self.layout:origin(row, column)
    self:scheduleAutosave()
    self:requestRefresh("ui")
end

function Game:boardView()
    local l = self.layout
    return l.gridX - (self.column - 1) * l.cell, l.gridY - (self.row - 1) * l.cell, l.cell,
        rectangle(l.gridX, l.gridY, l.columns * l.cell, l.rows * l.cell)
end

function Game:moveBounds(change)
    -- Cell bounds and edge endpoints use board coordinates before scaling.
    local row, column = change.row, change.column
    if change.index then
        local width = self.board.width
        row, column = math.floor((change.index - 1) / width) + 1, (change.index - 1) % width + 1
    end
    return column - 1, row - 1, change.right or column, change.bottom or row
end

function Game:revealPosition(x, y)
    local ox, oy, scale, area = self:boardView()
    local row, column = self.row, self.column
    local px, py = ox + x * scale, oy + y * scale
    if px < area.x or px >= area.x + area.w then
        column = column + math.floor((px - area.x - area.w / 2) / scale + 0.5)
    end
    if py < area.y or py >= area.y + area.h then
        row = row + math.floor((py - area.y - area.h / 2) / scale + 0.5)
    end
    self.overview = false
    self:moveViewport(row, column)
end

function Game:paintCheckTarget(bb)
    if self.overview or not self.checkTarget then return end
    local x1, y1, x2, y2, segment = self:moveBounds(self.checkTarget)
    local ox, oy, scale, area = self:boardView()
    local left, top = ox + math.min(x1, x2) * scale, oy + math.min(y1, y2) * scale
    local right, bottom = ox + math.max(x1, x2) * scale, oy + math.max(y1, y2) * scale
    if segment then
        if x1 ~= x2 and y1 ~= y2 then
            -- On a diagonal edge, mark the midpoint without covering its line.
            local x, y = (left + right) / 2, (top + bottom) / 2
            local radius = math.max(4, math.floor(math.sqrt((right - left)^2 + (bottom - top)^2) / 4))
            left, right, top, bottom = x - radius, x + radius, y - radius, y + radius
        else
            local padding = math.max(3, math.floor(math.min(12, (right - left + bottom - top) / 5)))
            left, right, top, bottom = left - padding, right + padding, top - padding, bottom + padding
        end
    end
    left, top = math.max(area.x, math.floor(left)), math.max(area.y, math.floor(top))
    right, bottom = math.min(area.x + area.w, math.ceil(right)), math.min(area.y + area.h, math.ceil(bottom))
    local width, height = right - left, bottom - top
    if width >= 5 and height >= 5 then
        Drawing.errorFrame(bb, left, top, width, height, self.palette.conflict)
        local band = math.max(1, math.min(3, math.floor(math.min(width, height) / 10)))
        if width >= 20 and height >= 20 then
            Drawing.border(bb, left + 2 * band, top + 2 * band,
                width - 4 * band, height - 4 * band, 1, BB.COLOR_WHITE)
        end
    end
end

local function segmentSpan(a, b, low, high)
    if a == b then return 0, 1 end
    local first, last = (low - a) / (b - a), (high - a) / (b - a)
    return math.min(first, last), math.max(first, last)
end

function Game:followUndo(changes)
    if self.overview then return end
    local ox, oy, scale, area = self:boardView()
    local left, top = (area.x - ox) / scale, (area.y - oy) / scale
    local right, bottom = left + area.w / scale, top + area.h / scale
    local cx, cy = (left + right) / 2, (top + bottom) / 2
    local nearestX, nearestY, distance
    for _, change in ipairs(changes) do
        local x1, y1, x2, y2, segment = self:moveBounds(change)
        if math.max(x1, x2) >= left and math.min(x1, x2) < right
            and math.max(y1, y2) >= top and math.min(y1, y2) < bottom then
            if not segment and x2 > left and y2 > top then return end
            if segment then
                local xStart, xEnd = segmentSpan(x1, x2, left, right)
                local yStart, yEnd = segmentSpan(y1, y2, top, bottom)
                if math.max(0, xStart, yStart) <= math.min(1, xEnd, yEnd) then return end
            end
        end
        local x, y = (x1 + x2) / 2, (y1 + y2) / 2
        local offset = (x - cx)^2 + (y - cy)^2
        if not distance or offset < distance or offset == distance and (y < nearestY or y == nearestY and x < nearestX) then
            nearestX, nearestY, distance = x, y, offset
        end
    end
    if distance then
        self:revealPosition(nearestX, nearestY)
        return true
    end
end

function Game:onButton(action)
    self:finishCycleTap()
    if action == "library" then return self:onClose() end
    if action == "clues" then
        self:showClues(self.selectedRow or self.row, self.selectedColumn or self.column)
    elseif action == "checkpoint" then
        self:showCheckpoint()
    elseif action == "check" then
        self:checkSolution()
    elseif action == "frontlight" then
        local FrontLightWidget = require("ui/widget/frontlightwidget")
        UIManager:show(FrontLightWidget:new{ modal = true })
    elseif action == "overview" then
        self.overview = not self.overview
        self:requestRefresh("ui")
    elseif action == "restart" then
        UIManager:show(ConfirmBox:new{
            text = "Clear all marks on this board?",
            ok_text = "Restart",
            ok_callback = function()
                if not self:canPlay() then return end
                local board = self.board
                local initial = board.initialMarks and board.initialMarks(board.puzzle) or string.rep(".", #board.cells)
                local changes = board:restoreCheckpoint(initial)
                if board.assists then changes = board:withAssists(changes, true) end
                self:changed(changes, true)
            end,
        })
    elseif action == "undo" then
        local changes = self.board:undoStroke()
        if changes then self:changed(changes, self:followUndo(changes)) end
    elseif action == "redo" then
        self:changed(self.board:redoStroke())
    elseif action == "minus" or action == "plus" then
        local zoom = self.zoom + (action == "plus" and 1 or -1)
        if zoom >= Viewport.minZoom and zoom <= Viewport.maxZoom then
            -- Overview always fits the entire board. Return to the playable
            -- grid so a zoom change is immediately visible.
            self.overview = false
            self.zoom = zoom
            self:resize()
            self:scheduleAutosave()
            self:requestRefresh("ui")
        end
    elseif self.mode ~= action then
        self.mode = action
        self:requestRefresh()
    end
    return true
end

function Game:markAt(row, column)
    if self.mode == "cycle" then return cycle[self.board:get(row, column)] end
    return marks[self.mode]
end

function Game:selectCell(row, column)
    if row == self.selectedRow and column == self.selectedColumn then return end
    self.selectedRow, self.selectedColumn = row, column
    if not self.suspended then self:requestRefresh() end
end

function Game:canPlay()
    return not self.batteryCheck or self.batteryCheck(true)
end

function Game:guardGesture(gesture)
    if self.suspended or Device.screen_saver_mode then return true end
    if not self.batteryCheck then return false end
    local library = self.buttons and self.buttons.library
    local kind = gesture.ges
    local leaving = kind == "tap" and gesture.pos and library
        and contains(library, gesture.pos.x, gesture.pos.y)
    -- KOReader sends an initial touch before its tap/release. Opening a
    -- modal on that initial event would swallow the Library button's tap.
    -- Still enforce the lock and flush pending moves, but defer the warning
    -- until a completed gesture, and never raise it while leaving.
    local finished = kind == "tap" or kind:match("_release$") or kind:match("swipe$")
    local interactive = not leaving and finished and true or false
    if self.batteryCheck(interactive, true, not interactive) then return false end
    if leaving then self:onClose() end
    return true
end

function Game:onGesture(gesture)
    if self:guardGesture(gesture) then return true end
    return InputContainer.onGesture(self, gesture)
end

function Game:paintTap(row, column, double)
    self:selectCell(row, column)
    local mark = self:markAt(row, column)
    if mark then
        self.board:beginStroke(row, column, double and cycle[mark] or mark)
        self:changed(self.board:finishStroke(double))
    end
end

function Game:finishCycleTap(double)
    local tap = self.cycleTap
    if not tap then return end
    self.cycleTap = nil
    UIManager:unschedule(tap.commit)
    self:paintTap(tap.row, tap.column, double)
end

function Game:queueCycleTap(row, column)
    local tap = { row = row, column = column }
    tap.commit = function()
        if self.cycleTap == tap then self:finishCycleTap() end
    end
    self.cycleTap = tap
    UIManager:scheduleIn(self.cycleTapDelay, tap.commit)
end

function Game:onTap(_, gesture)
    if self.motion then self:finishMotion() end
    local x, y, l = gesture.pos.x, gesture.pos.y, self.layout
    local row, column = l:cellAt(x, y, self.row, self.column)
    local tap = self.cycleTap
    if tap and row == tap.row and column == tap.column then
        self:finishCycleTap(true)
        return true
    end
    self:finishCycleTap()
    for action, button in pairs(self.buttons) do
        if contains(button, x, y) then return self:onButton(action) end
    end
    if self.overview then
        local startX, startY, cell = l:overview()
        if contains(rectangle(startX, startY, self.board.width * cell, self.board.height * cell), x, y) then
            self.overview = false
            self:moveViewport(math.floor((y - startY) / cell) + 1 - math.floor(l.rows / 2),
                math.floor((x - startX) / cell) + 1 - math.floor(l.columns / 2))
        end
        return true
    end
    if row then
        if self.mode == "cycle" and self.cycleTapDelay then self:queueCycleTap(row, column)
        else self:paintTap(row, column) end
    elseif x >= l.pad and x < l.gridX then
        local clueRow = l:cellAt(l.gridX, y, self.row, self.column)
        if clueRow then self:showClues(clueRow) end
    elseif y >= l.headerY and y < l.gridY then
        local _, clueColumn = l:cellAt(x, l.gridY, self.row, self.column)
        if clueColumn then self:showClues(nil, clueColumn) end
    end
    return true
end

function Game:onHold(_, gesture)
    self:finishCycleTap()
    if not self.overview then
        local row, column = self.layout:cellAt(gesture.pos.x, gesture.pos.y, self.row, self.column)
        if row then self:showClues(row, column) end
    end
    return true
end

function Game:beginMotion(start, multi)
    self:finishCycleTap()
    local l = self.layout
    if self.overview or not start or not contains(rectangle(l.pad, l.headerY,
        l.gridX - l.pad + l.columns * l.cell, l.gridY - l.headerY + l.rows * l.cell), start.x, start.y) then
        return
    end
    local row, column = l:cellAt(start.x, start.y, self.row, self.column)
    self.motion = { start = start, row = self.row, column = self.column, multi = multi,
        leftReveal = self.column == 1 and l.leftReveal or 0, topReveal = self.row == 1 and l.topReveal or 0,
        paint = not multi and row and self:markAt(row, column) }
    if self.motion.paint then
        self.motion.selectedRow, self.motion.selectedColumn = self.selectedRow, self.selectedColumn
        self:selectCell(row, column)
        if self.board:beginStroke(row, column, self.motion.paint) then
            self:preview(row, column, row, column)
        end
    end
end

function Game:preview(firstRow, firstColumn, lastRow, lastColumn, refreshType)
    if not firstRow then return end
    local l = self.layout
    firstRow, firstColumn = math.max(firstRow, self.row), math.max(firstColumn, self.column)
    lastRow = math.min(lastRow, self.row + l.rows - 1)
    lastColumn = math.min(lastColumn, self.column + l.columns - 1)
    if firstRow > lastRow or firstColumn > lastColumn then return end
    self:requestRefresh(refreshType or "fast", rectangle(l.gridX + (firstColumn - self.column) * l.cell,
        l.gridY + (firstRow - self.row) * l.cell,
        (lastColumn - firstColumn + 1) * l.cell, (lastRow - firstRow + 1) * l.cell))
end

function Game:cancelEdgePan()
    if self.edgePan then
        UIManager:unschedule(self.edgePan)
        self.edgePan = nil
    end
end

function Game:edgeOrigin()
    local l, stroke, motion = self.layout, self.board.stroke, self.motion
    local pos = motion.position
    local row, column, margin = self.row, self.column, math.floor(l.cell / 3)
    -- A drag can reach the edge before it enters a second cell.
    local dx, dy = pos.x - motion.start.x, pos.y - motion.start.y
    local axis = stroke.axis or (math.abs(dx) >= math.abs(dy) and "row" or "column")
    if axis == "row" then
        if pos.x < l.gridX + margin and (stroke.axis or dx < 0) then
            column = column - 1
        elseif pos.x >= l.gridX + l.columns * l.cell - margin and (stroke.axis or dx > 0) then
            column = column + 1
        end
    else
        if pos.y < l.gridY + margin and (stroke.axis or dy < 0) then
            row = row - 1
        elseif pos.y >= l.gridY + l.rows * l.cell - margin and (stroke.axis or dy > 0) then
            row = row + 1
        end
    end
    return l:origin(row, column)
end

function Game:scheduleEdgePan(delay)
    local row, column = self:edgeOrigin()
    if row == self.row and column == self.column then
        self:cancelEdgePan()
    elseif not self.edgePan then
        local function pan()
            if self.edgePan ~= pan then return end
            self.edgePan = nil
            self.row, self.column = self:edgeOrigin()
            self.motion.scrolled = true
            local pos = self.motion.position
            self.board:extendStroke(self.layout:cellAt(pos.x, pos.y, self.row, self.column, true))
            self:requestRefresh("fast")
            self:scheduleEdgePan(0.22)
        end
        self.edgePan = pan
        UIManager:scheduleIn(delay, pan)
    end
end

function Game:onPan(_, gesture)
    if not self.motion then self:beginMotion(gesture.start_pos) end
    if self.motion and self.motion.paint then
        self.motion.position = gesture.pos
        local row, column = self.layout:cellAt(gesture.pos.x, gesture.pos.y, self.row, self.column, true)
        self:preview(self.board:extendStroke(row, column))
        self:scheduleEdgePan(0.38)
    elseif self.motion and not self.motion.multi and Refresh.livePan(self.display) then
        -- LCD/OLED can redraw as the finger moves. Keep the original gesture
        -- anchor so repeated events and the final release never double-pan.
        self.motion.livePan = true
        self:panMotion(self.motion, gesture.pos)
    end
    return true
end

local function round(value) return value >= 0 and math.floor(value + 0.5) or math.ceil(value - 0.5) end

function Game:panMotion(motion, position)
    local cell = self.layout.cell
    local rawRow = motion.row - (motion.topReveal or 0) + round((motion.start.y - position.y) / cell)
    local rawColumn = motion.column - (motion.leftReveal or 0) + round((motion.start.x - position.x) / cell)
    local revealChanged = self:applyClueReveal(1 - rawColumn, 1 - rawRow)
    local row, column = self.layout:origin(rawRow, rawColumn)
    if revealChanged or row ~= self.row or column ~= self.column then
        self.row, self.column = row, column
        motion.scrolled = true
        self:requestRefresh(motion.multi and "fast" or "ui")
    end
end

function Game:finishMotion(position)
    self:cancelEdgePan()
    local motion = self.motion
    self.motion = nil
    if not motion then return end
    if motion.paint then
        if position then
            local row, column = self.layout:cellAt(position.x, position.y, self.row, self.column, true)
            self.board:extendStroke(row, column)
        end
        local changes = self.board:finishStroke()
        if changes then
            self:changed(changes, motion.scrolled)
            return
        end
    elseif position then
        self:panMotion(motion, position)
    end
    if motion.scrolled and not self.suspended then
        self:scheduleAutosave()
        self:requestRefresh("ui")
    end
end

function Game:cancelSingleTouch()
    local motion = self.motion
    if not motion or motion.multi then return end
    self:cancelEdgePan()
    self.motion = nil
    if motion.paint then
        self.board:cancelStroke()
        self.row, self.column = motion.row, motion.column
        self.selectedRow, self.selectedColumn = motion.selectedRow, motion.selectedColumn
        self:requestRefresh("ui")
    elseif motion.livePan and motion.scrolled then
        -- A second finger can reclassify the same contact as a multi-touch
        -- gesture. Roll back the provisional viewport before applying it.
        self:applyClueReveal(motion.leftReveal, motion.topReveal)
        self.row, self.column = self.layout:origin(motion.row, motion.column)
        self:requestRefresh("ui")
    end
end

function Game:onPanRelease(_, gesture)
    if self.motion and not self.motion.multi then self:finishMotion(gesture.pos) end
    return true
end

function Game:onSwipe(_, gesture)
    if not self.motion then self:beginMotion(gesture.pos) end
    if self.motion and not self.motion.multi then self:finishMotion(gesture.end_pos) end
    return true
end
Game.onMultiSwipe = Game.onSwipe

function Game:onTwoFingerPan(_, gesture)
    self:cancelSingleTouch()
    if not self.motion then
        local start = gesture.start_pos
        if not start and gesture.relative then
            start = { x = gesture.pos.x - gesture.relative.x, y = gesture.pos.y - gesture.relative.y }
        end
        self:beginMotion(start, true)
    end
    if self.motion then self:panMotion(self.motion, gesture.pos) end
    return true
end
Game.onTwoFingerHoldPan = Game.onTwoFingerPan

function Game:onTwoFingerPanRelease(_, gesture)
    self:cancelSingleTouch()
    self:finishMotion(gesture.pos)
    return true
end
Game.onTwoFingerHoldPanRelease = Game.onTwoFingerPanRelease

function Game:onTwoFingerSwipe(_, gesture)
    self:cancelSingleTouch()
    if not self.motion then self:beginMotion(gesture.pos, true) end
    self:finishMotion(gesture.end_pos)
    return true
end

function Game:onInwardPan()
    self:cancelSingleTouch()
    return true
end
Game.onOutwardPan = Game.onInwardPan

function Game:onPinch()
    self:cancelSingleTouch()
    self:finishMotion()
    return true
end
Game.onSpread = Game.onPinch
Game.onRotate = Game.onPinch
Game.onTwoFingerTap = Game.onPinch

function Game:onSuspend()
    -- KOReader has already drawn the screensaver. Finish any stroke in memory.
    self.suspended = true
    self:cancelAutosave()
    self:finishCycleTap()
    self:finishMotion()
end

function Game:scheduleAutosaveAfterWake()
    if not self.pendingSave and not self:viewChanged() then return end
    -- An overdue save should happen after the wake repaint.
    UIManager:setDirty(nil, function()
        if UIManager:isWidgetShown(self) then self:scheduleAutosave() end
    end)
end

function Game:refreshAfterWake()
    if self.layout.width ~= screen:getWidth() or self.layout.height ~= screen:getHeight() then
        self:resize()
    end
    self.frame = nil
    self:requestRefresh("full")
end

function Game:onResume()
    self.suspended = false
    if not Device.screen_saver_mode then self:refreshAfterWake() end
    self:scheduleAutosaveAfterWake()
end

function Game:onOutOfScreenSaver()
    -- A screensaver that waits for a tap or gesture closes after Resume.
    if not self.suspended then
        self:refreshAfterWake()
        self:scheduleAutosaveAfterWake()
    end
end

function Game:onSetDimensions()
    if self.suspended or Device.screen_saver_mode then return end
    self:finishCycleTap()
    self:finishMotion()
    self:resize()
    self:scheduleAutosave()
    self:requestRefresh("full")
end

function Game:onClose()
    self:finishCycleTap()
    self:finishMotion()
    if self:save() then
        UIManager:close(self, "full")
        self.onExit()
    end
    return true
end

function Game:onCloseWidget()
    if self.cycleTap then
        UIManager:unschedule(self.cycleTap.commit)
        self.cycleTap = nil
    end
    self:cancelAutosave()
    self:cancelEdgePan()
    self:freeBuffers()
end

return Game
