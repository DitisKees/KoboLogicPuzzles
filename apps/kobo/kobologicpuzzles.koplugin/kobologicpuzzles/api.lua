local JSON = require("json")
local Puzzle = require("kobologicpuzzles/puzzle")
local Trapper = require("ui/trapper")
local http = require("socket.http")
local ltn12 = require("ltn12")
local socketutil = require("socketutil")
local url = require("socket.url")

local API = {}
local Slitherlink = require("kobologicpuzzles/slitherlinkboard")
local jsonNull = JSON.util.null
local decodeResponse = JSON.decode.getDecoder({ initialObject = true, others = { allowUndefined = false, null = jsonNull } })

-- Keep a value at every clue index. Optional null fields elsewhere still become nil.
local function normalizeNulls(values)
    local clues = values.game == "fill-a-pix" and values.clues
    for key, value in pairs(values) do
        if value == jsonNull then
            values[key] = nil
        elseif type(value) == "table" then
            if value == clues then
                for index, clue in pairs(value) do
                    if clue == jsonNull then value[index] = false end
                end
            else
                normalizeNulls(value)
            end
        end
    end
end

function API.normalize(address)
    address = address:match("^%s*(.-)%s*$"):gsub("/+$", "")
    address = address:gsub("/api/v[12]$", "")
    local parsed = url.parse(address)
    if parsed and parsed.scheme == "http" and parsed.host and parsed.host ~= ""
        and not address:find("[@%?#%s]") then return address end
end

local function request(server, method, path, payload)
    local chunks = {}
    local headers = { accept = "application/json" }
    local body
    if payload then
        for _, key in ipairs({ "cachedUnstartedPuzzleIds", "excludedPuzzleIds", "boards" }) do
            if payload[key] then JSON.util.InitArray(payload[key]) end
        end
        for _, board in ipairs(payload.boards or {}) do
            if type(board.marks) == "table" then JSON.util.InitArray(board.marks) end
        end
        body = JSON.encode(payload)
        headers["content-type"] = "application/json"
        headers["content-length"] = #body
    end
    socketutil:set_timeout(45, 90)
    local ok, _, status = pcall(http.request, {
        url = server .. "/api/v2" .. path, method = method, headers = headers,
        source = body and ltn12.source.string(body), sink = socketutil.table_sink(chunks), redirect = false,
    })
    socketutil:reset_timeout()
    if not ok then return nil, "The network request failed." end
    local code = tonumber(status)
    if not code then return nil, "Could not reach the server. " .. tostring(status or "") end
    local decoded, reply = pcall(decodeResponse, table.concat(chunks))
    if decoded and type(reply) == "table" then normalizeNulls(reply) end
    if code < 200 or code >= 300 then
        local detail = decoded and type(reply) == "table" and (reply.detail or reply.title)
        return nil, "Server returned HTTP " .. status .. (type(detail) == "string" and (". " .. detail) or ""), code
    end
    if not decoded or type(reply) ~= "table" then return nil, "The server did not return a valid JSON response." end
    if (path == "/restore" or path:match("^/restore%?")) and not JSON.util.IsArray(reply) then
        return nil, "The server did not return an array."
    end
    if (path == "/progress" or path == "/progress/read") and reply.boards ~= nil
        and (type(reply.boards) ~= "table" or not JSON.util.IsArray(reply.boards)) then
        return nil, "The server did not return a progress list."
    end
    if (path == "/offline-queue" or path:match("^/puzzles%?")) and
        (type(reply.puzzles) ~= "table" or not JSON.util.IsArray(reply.puzzles)) then
        return nil, "The server did not return a puzzle list."
    end
    return reply
end

function API.capabilities(request)
    local reply, err, status = request("GET", "/capabilities", nil, "Checking puzzle server…")
    if not reply and status ~= 404 then return nil, err end
    local unsupportedServer = "The home server must support puzzle API v2. Check its URL and configuration."
    if not reply or reply.apiVersion ~= 2 or reply.schemaVersion ~= 1 or type(reply.games) ~= "table" then
        return nil, unsupportedServer
    end
    local games = { advancedFilters = reply.advancedFilters == true, extraCollections = reply.extraCollections == true,
        progressSync = reply.progressSync == true }
    for _, game in ipairs(reply.games) do
        if Puzzle.gameNames[game] then games[game] = true end
    end
    if games.slitherlink and type(reply.slitherlinkSources) == "table" then
        games.slitherlinkSources = {}
        for source, name in pairs(reply.slitherlinkSources) do
            if Slitherlink.validSource(source) and type(name) == "string" and #name > 0 and #name <= 320 then
                games.slitherlinkSources[source] = name
            end
        end
    end
    games.puzzleSources = {}
    if type(reply.puzzleSources) == "table" then
        for game, sources in pairs(reply.puzzleSources) do
            if games[game] and type(sources) == "table" then
                games.puzzleSources[game] = {}
                for source, info in pairs(sources) do
                    if Slitherlink.validSource(source) and type(info) == "table" and type(info.name) == "string"
                        and #info.name > 0 and #info.name <= 320 then
                        games.puzzleSources[game][source] = Puzzle.sourceLabel(game, source, info.name, info.kind)
                    end
                end
            end
        end
    end
    if not games.nonogram then return nil, unsupportedServer end
    return games
end

function API.request(server, method, path, payload, message)
    local completed, reply, err, status = Trapper:dismissableRunInSubprocess(function()
        return request(server, method, path, payload)
    end, message)
    if not completed then return nil, "Request cancelled." end
    return reply, err or (not reply and "The network task could not finish." or nil), status
end

return API
