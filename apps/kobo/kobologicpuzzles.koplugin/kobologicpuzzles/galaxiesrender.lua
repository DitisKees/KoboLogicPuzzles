local Drawing = require("kobologicpuzzles/drawing")
local RegionStyle = require("kobologicpuzzles/regionstyle")
local BB = require("ffi/blitbuffer")

local Render = {}

local function round(value) return math.floor(value + 0.5) end

local function paintBoard(bb, board, ox, oy, scale, shade, mode, left, top, palette, fills)
    local viewWidth, viewHeight = bb:getWidth(), bb:getHeight()
    bb:fill(BB.COLOR_WHITE)
    local width, height = board.width, board.height
    local firstCol = math.max(0, math.floor((left - ox) / scale) - 1)
    local firstRow = math.max(0, math.floor((top - oy) / scale) - 1)
    local lastCol = math.min(width - 1, math.ceil((left + viewWidth - ox) / scale))
    local lastRow = math.min(height - 1, math.ceil((top + viewHeight - oy) / scale))
    local xs, ys = {}, {}
    -- Round in board-view coordinates so a clipped repaint lands on the same pixels.
    for col = firstCol, lastCol + 1 do xs[col] = round(ox + col * scale) - left end
    for row = firstRow, lastRow + 1 do ys[row] = round(oy + row * scale) - top end

    local fill = mode == "picture" and BB.COLOR_BLACK or BB.COLOR_GRAY_6
    for row = firstRow, lastRow do
        for col = firstCol, lastCol do
            local index=row*width+col+1
            local tint=mode~="picture" and fills and fills[index]
            if tint or shade[index] then
                Drawing.rect(bb,xs[col],ys[row],xs[col+1]-xs[col],ys[row+1]-ys[row],tint or fill)
            end
        end
    end
    if mode == "picture" then return end

    local hideWhiteOutlines = mode == "overview" and not fills
    local guideWidth = scale >= 16 and 2 or 1
    local wallWidth = math.max(scale >= 5 and guideWidth + 1 or 1, math.floor(scale / 11))
    if scale >= 2 then
        for row = firstRow, lastRow do
            local y, nextY = ys[row], ys[row + 1]
            for col = firstCol, lastCol do
                local x, nextX = xs[col], xs[col + 1]
                local cell = row * width + col + 1
                local shaded = shade[cell]
                if shaded ~= false then
                    local color = shaded and BB.COLOR_LIGHT_GRAY or BB.COLOR_GRAY_7
                    if not hideWhiteOutlines or row == 0 or shade[cell - width] ~= false then
                        bb:paintRect(x, y, nextX - x, guideWidth, color)
                    end
                    if not hideWhiteOutlines or col == 0 or shade[cell - 1] ~= false then
                        bb:paintRect(x, y, guideWidth, nextY - y, color)
                    end
                end
                if scale >= 9 and row > 0 and board.state[board:horizontal(row, col)] == "x" then
                    bb:paintRect(round((x + nextX) / 2) - 1, y - 2, 3, 5, BB.COLOR_GRAY_4)
                end
                if scale >= 9 and col > 0 and board.state[board:vertical(row, col)] == "x" then
                    bb:paintRect(x - 2, round((y + nextY) / 2) - 1, 5, 3, BB.COLOR_GRAY_4)
                end
            end
        end
    end

    local radius = math.max(1, round(scale * 0.16))
    local halo = radius + 1
    for row = firstRow, lastRow do
        for _, center in ipairs(board.dotsByRow[row] or {}) do
            local x = round(ox + center.x * scale / 2) - left
            local y = round(oy + center.y * scale / 2) - top
            if x + halo >= 0 and x - halo < viewWidth and y + halo >= 0 and y - halo < viewHeight then
                bb:paintCircle(x, y, halo, BB.COLOR_WHITE)
                if palette and palette.regionColors and board.puzzle.metadata.picture and
                    shade[math.floor((center.y-1)/2)*width+math.floor((center.x-1)/2)+1]~=nil then
                    Drawing.circle(bb,x,y,halo,palette.satisfied,1)
                end
                bb:paintCircle(x, y, radius, BB.COLOR_BLACK)
                if not center.black then
                    if radius > 1 then bb:paintCircle(x, y, radius - 1, BB.COLOR_WHITE)
                    else bb:setPixelClamped(x, y, BB.COLOR_WHITE) end
                end
            end
        end
    end

    -- Draw walls over grid guides and clue halos so intersections stay solid.
    for row = firstRow, lastRow do
        local y, nextY = ys[row], ys[row + 1]
        for col = firstCol, lastCol do
            local x, nextX = xs[col], xs[col + 1]
            local cell = row * width + col + 1
            if not hideWhiteOutlines or shade[cell] ~= false then
                if row == 0 or (not hideWhiteOutlines or shade[cell - width] ~= false)
                    and board.state[board:horizontal(row, col)] == "#" then
                    bb:paintRect(x, y, nextX - x + 1, wallWidth, BB.COLOR_BLACK)
                end
                if col == 0 or (not hideWhiteOutlines or shade[cell - 1] ~= false)
                    and board.state[board:vertical(row, col)] == "#" then
                    bb:paintRect(x, y, wallWidth, nextY - y + 1, BB.COLOR_BLACK)
                end
                if hideWhiteOutlines then
                    if col == width - 1 then
                        bb:paintRect(nextX, y, wallWidth, nextY - y + (row == height - 1 and wallWidth or 1),
                            BB.COLOR_BLACK)
                    end
                    if row == height - 1 then
                        bb:paintRect(x, nextY, nextX - x + 1, wallWidth, BB.COLOR_BLACK)
                    end
                end
            end
        end
    end
    if hideWhiteOutlines then return end
    local x1, y1 = round(ox) - left, round(oy) - top
    local x2, y2 = round(ox + width * scale) - left, round(oy + height * scale) - top
    bb:paintRect(x2, y1, wallWidth, y2 - y1 + wallWidth, BB.COLOR_BLACK)
    bb:paintRect(x1, y2, x2 - x1 + wallWidth, wallWidth, BB.COLOR_BLACK)
end

function Render.fills(board,palette)
    if not palette or not palette.regionColors or board.puzzle.metadata.picture then return nil end
    local _,owners=board:regions()
    local colors=RegionStyle.assign(owners,board.width,board.height,palette)
    local fills={}
    for i,owner in pairs(owners) do fills[i]=colors[owner] end
    return fills
end

function Render.paint(bb, board, ox, oy, scale, shade, mode, clip, palette, fills)
    if not clip then
        paintBoard(bb,board,ox,oy,scale,shade,mode,0,0,palette,fills)
        return
    end

    -- A blitbuffer viewport shares the parent stride. Render fills into owned rows.
    local patch = BB.new(clip.w, clip.h, bb:getType())
    patch:setInverse(bb:getInverse())
    paintBoard(patch,board,ox,oy,scale,shade,mode,clip.x,clip.y,palette,fills)
    bb:blitFrom(patch, clip.x, clip.y)
    patch:free()
end

return Render
