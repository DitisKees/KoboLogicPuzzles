local ObjectRender = require("kobologicpuzzles/objectrender")
local RegionStyle = require("kobologicpuzzles/regionstyle")
local Shakashaka = require("kobologicpuzzles/shakashakaboard")
local FillAPix = require("kobologicpuzzles/fillapixboard")
local FillAPixGame = require("kobologicpuzzles/fillapixgame")
local GroupColors = require("kobologicpuzzles/groupcolors")
local Display = require("kobologicpuzzles/displayprofile")
local Palette = require("kobologicpuzzles/palette")
local Logic = require("kobologicpuzzles/logicboard")
local Akari = require("kobologicpuzzles/akariboard")
local BB = require("ffi/blitbuffer")
local Galaxies = require("kobologicpuzzles/galaxiesboard")
local GalaxiesRender = require("kobologicpuzzles/galaxiesrender")
local Hashi = require("kobologicpuzzles/hashiboard")
local HashiRender = require("kobologicpuzzles/hashirender")
local Link = require("kobologicpuzzles/linkapixboard")
local Nurikabe = require("kobologicpuzzles/nurikabeboard")
local Placement = require("kobologicpuzzles/placementboard")
local RenderImage = require("ui/renderimage")
local Slitherlink = require("kobologicpuzzles/slitherlinkboard")
local SlitherlinkRender = require("kobologicpuzzles/slitherlinkrender")
local Shikaku = require("kobologicpuzzles/shikakuboard")
local ShikakuGame = require("kobologicpuzzles/shikakugame")
local ShakashakaGame = require("kobologicpuzzles/shakashakagame")
local Widget = require("ui/widget/widget")

local Thumbnail = Widget:extend{}
local colors = { [string.byte("t")] = BB.COLOR_GRAY_5, [string.byte("#")] = BB.COLOR_BLACK, [string.byte("x")] = BB.COLOR_GRAY_B }

function Thumbnail:render()
    local puzzle, marks = self.record.puzzle, self.record.marks
    local profile = Display.resolve(self.displayProfile)
    local linkBoard, linkPalette
    local palette=Palette.get(profile)
    if puzzle.game == "shikaku" or puzzle.game == "shakashaka" then
        local scale = (self.dimen.w - 2) / math.max(puzzle.width, puzzle.height)
        self.preview = BB.new(math.max(1, math.floor(puzzle.width * scale)),
            math.max(1, math.floor(puzzle.height * scale)), profile.bufferType)
        self.preview:fill(BB.COLOR_WHITE)
        if puzzle.game == "shikaku" then
            local board=Shikaku:new(puzzle,marks)
            local colors=profile.color and RegionStyle.assign(board.owners,board.width,board.height,palette)
            ShikakuGame.paintRectangles(self.preview,board.rectangles,0,0,scale,palette,colors)
        else
            ShakashakaGame.paintTiles(self.preview,puzzle,marks,0,0,scale,
                profile.color and Shakashaka:new(puzzle,marks).clueStates,palette)
        end
        return
    end
    if puzzle.game == "galaxies" then
        local board = Galaxies:new(puzzle, marks)
        local scale = (self.dimen.w - 4) / math.max(board.width, board.height)
        self.preview = BB.new(math.ceil(board.width * scale) + 2, math.ceil(board.height * scale) + 2, profile.bufferType)
        GalaxiesRender.paint(self.preview,board,1,1,scale,board:regions(),
            self.record.completed and puzzle.metadata.picture and "picture",nil,palette,GalaxiesRender.fills(board,palette))
        return
    end
    if puzzle.game == "slitherlink" then
        local board = Slitherlink:new(puzzle, marks)
        local scale = (self.dimen.w - 4) / math.max(1, board.width, board.height)
        local width, height = math.ceil(board.width * scale) + 2, math.ceil(board.height * scale) + 2
        self.preview = BB.new(width, height, profile.bufferType)
        SlitherlinkRender.paint(self.preview, board, 1, 1, scale, nil, true, {palette=palette})
        return
    end
    if puzzle.game == "hashi" then
        local size = self.dimen.w - 2
        local longest = math.max(puzzle.width, puzzle.height)
        local cell = math.max(1, math.floor(size / longest))
        local width, height = puzzle.width * cell, puzzle.height * cell
        local source = BB.new(width, height, profile.bufferType)
        HashiRender.paint(source, Hashi:new(puzzle, marks), 0, 0, cell, { x = 0, y = 0, w = width, h = height },nil,nil,false,nil,palette)
        if math.max(width, height) <= size then
            self.preview = source
        else
            self.preview = RenderImage:scaleBlitBuffer(source, math.max(1, math.floor(size * puzzle.width / longest)),
                math.max(1, math.floor(size * puzzle.height / longest)))
        end
        return
    end
    if profile.color and puzzle.game=="fill-a-pix" then
        local board=FillAPix:new(puzzle,marks)
        local scale=(self.dimen.w-2)/math.max(board.width,board.height)
        self.preview=BB.new(math.max(1,math.floor(board.width*scale)),math.max(1,math.floor(board.height*scale)),profile.bufferType)
        self.preview:fill(BB.COLOR_WHITE)
        for i,mark in ipairs(board.cells) do
            local col,row=(i-1)%board.width,math.floor((i-1)/board.width)
            local x,y=math.floor(col*scale),math.floor(row*scale)
            local w,h=math.floor((col+1)*scale)-x,math.floor((row+1)*scale)-y
            if w>0 and h>0 and mark~="." then
                self.preview:paintRect(x,y,w,h,mark=="#" and BB.COLOR_BLACK or BB.COLOR_LIGHT_GRAY)
            end
        end
        FillAPixGame.paintClueOverview(self.preview,board,0,0,scale,palette)
        return
    end
    if puzzle.game == "link-a-pix" then
        local board = Link:new(puzzle, marks)
        if profile.color then linkBoard, linkPalette = board, Palette.get(profile) end
        local visible = {}
        for i = 1, #board.cells do
            local style = board.clueStates[i]
            visible[i] = style == "ink" and "#" or (style == "path" or board.clues[i]) and "x" or "."
        end
        marks = table.concat(visible)
    end
    if profile.color and (puzzle.game == "masyu" or puzzle.game == "yajilin") then
        local board=Logic:new(puzzle,marks)
        local scale=(self.dimen.w-2)/math.max(puzzle.width,puzzle.height)
        self.preview=BB.new(math.max(1,math.floor(puzzle.width*scale)), math.max(1,math.floor(puzzle.height*scale)),profile.bufferType)
        self.preview:fill(BB.COLOR_WHITE)
        for i,mark in ipairs(board.cells) do
            local col,row=(i-1)%board.width,math.floor((i-1)/board.width)
            local x,y=math.floor(col*scale),math.floor(row*scale)
            local w,h=math.floor((col+1)*scale)-x,math.floor((row+1)*scale)-y
            if w>0 and h>0 then
                local v=tonumber(mark,16)
                if v then GroupColors.paintMask(self.preview,x,y,w,h,v,BB.COLOR_BLACK)
                elseif mark=="#" then self.preview:paintRect(x,y,w,h,BB.COLOR_BLACK)
                elseif board:getOverviewMark(row+1,col+1)~="." then self.preview:paintRect(x,y,w,h,BB.COLOR_LIGHT_GRAY) end
            end
        end
        return
    end
    if profile.color and (puzzle.game=="nurikabe" or puzzle.game=="tapa" or puzzle.game=="heyawake" or puzzle.game=="fillomino") then
        local board=(puzzle.game=="nurikabe" and Nurikabe or Logic):new(puzzle,marks)
        local scale=(self.dimen.w-2)/math.max(puzzle.width,puzzle.height)
        self.preview=BB.new(math.max(1,math.floor(puzzle.width*scale)),math.max(1,math.floor(puzzle.height*scale)),profile.bufferType)
        self.preview:fill(BB.COLOR_WHITE)
        local owners,regionColors,graph,states=RegionStyle.grid(board,palette)
        RegionStyle.paintGrid(self.preview,board,palette,owners,regionColors,graph,0,0,scale,nil,nil,states)
        return
    end
    if Logic.games[puzzle.game] then
        local board, visible = Logic:new(puzzle, marks), {}
        for row=1,puzzle.height do for col=1,puzzle.width do visible[#visible+1]=board:getOverviewMark(row,col) end end
        marks=table.concat(visible)
    end
    if profile.color and (puzzle.game=="akari" or puzzle.game=="tents" or puzzle.game=="battleships") then
        local board=(puzzle.game=="akari" and Akari or Placement):new(puzzle,marks)
        local scale=(self.dimen.w-2)/math.max(board.width,board.height)
        self.preview=BB.new(math.max(1,math.floor(board.width*scale)),math.max(1,math.floor(board.height*scale)),profile.bufferType)
        self.preview:fill(BB.COLOR_WHITE)
        ObjectRender.paint(self.preview,board,0,0,scale,palette)
        return
    end
    if puzzle.game == "akari" then
        local board, visible = Akari:new(puzzle, marks), {}
        for row = 1, puzzle.height do
            for col = 1, puzzle.width do visible[#visible + 1] = board:getOverviewMark(row, col) end
        end
        marks = table.concat(visible)
    end
    if puzzle.game == "nurikabe" and not marks then marks = Nurikabe.initialMarks(puzzle) end
    if puzzle.game == "tents" or puzzle.game == "battleships" then
        marks = marks or Placement.initialMarks(puzzle)
        if puzzle.game == "tents" then
            local visible = {}
            for i = 1, #marks do visible[i] = puzzle.givens:sub(i, i) == "t" and "t" or marks:sub(i, i) end
            marks = table.concat(visible)
        end
    end
    local source = BB.new(puzzle.width, puzzle.height, linkBoard and profile.bufferType or BB.TYPE_BB8)
    source:fill(BB.COLOR_WHITE)
    for index = 0, #marks - 1 do
        local color = colors[marks:byte(index + 1)]
        if linkBoard and linkBoard.clueStates[index+1] == "path" then color=linkPalette.groupActive end
        if color then source:setPixel(index % puzzle.width, math.floor(index / puzzle.width), color) end
    end

    local scale = (self.dimen.w - 2) / math.max(puzzle.width, puzzle.height)
    local width = math.max(1, math.floor(scale * puzzle.width + 0.5))
    local height = math.max(1, math.floor(scale * puzzle.height + 0.5))
    if scale > 1 then
        self.preview = source:scale(width, height)
        source:free()
    else
        self.preview = RenderImage:scaleBlitBuffer(source, width, height)
    end
end

function Thumbnail:paintTo(bb, x, y)
    local key = Display.resolve(self.displayProfile).key
    if key ~= self.displayKey then self:free(); self.displayKey = key end
    if not self.preview then self:render() end
    local width, height = self.preview:getWidth(), self.preview:getHeight()
    x = x + math.floor((self.dimen.w - width) / 2)
    y = y + math.floor((self.dimen.h - height) / 2)
    bb:blitFrom(self.preview, x, y)
    bb:paintBorder(x - 1, y - 1, width + 2, height + 2, 1, BB.COLOR_GRAY_6)
end

function Thumbnail:free()
    if self.preview then
        self.preview:free()
        self.preview = nil
    end
end

return Thumbnail
