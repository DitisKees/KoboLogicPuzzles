local JSON = require("json")
local Puzzle = require("kobologicpuzzles/puzzle")
local Trapper = require("ui/trapper")
local http = require("socket.http")
local ltn12 = require("ltn12")
local socketutil = require("socketutil")
local url = require("socket.url")
local TLS = require("kobologicpuzzles/tls")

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
    if type(address) ~= "string" then return nil end
    address = address:match("^%s*(.-)%s*$"):gsub("/+$", "")
    address = address:gsub("/api/v[12]$", "")
    if address:find("[@%%?#%s\\]") or address:find("[%z\1-\31\127]") or #address > 2048 then return nil end
    local parsed = url.parse(address)
    if not parsed or not parsed.host or parsed.host == "" or parsed.userinfo then return nil end
    local port = tonumber(parsed.port or (parsed.scheme == "https" and 443 or 80))
    if not port or port % 1 ~= 0 or port < 1 or port > 65535 then return nil end
    for segment in (parsed.path or ""):gmatch("[^/]+") do
        if segment == "." or segment == ".." then return nil end
    end
    if parsed.scheme == "http" then return address end
    if parsed.scheme == "https" and TLS.origin(address) then return address end
end

function API.validToken(token)
    return type(token) == "string" and #token == 64 and token:match("^%x+$") ~= nil
end

local function request(server, method, path, payload, token, caFile)
    server = API.normalize(server)
    if not server then return nil, "Invalid puzzle server URL." end
    local secure = server:match("^https://") ~= nil
    if token and (not secure or not API.validToken(token)) then
        return nil, "An API token requires a valid HTTPS server and token."
    end
    local chunks, size = {}, 0
    local headers = { accept = "application/json" }
    if token then headers.authorization = "Bearer " .. token end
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
    local address = server .. "/api/v2" .. path
    -- Restore can legitimately be larger than ordinary responses; keep an absolute cap.
    local limit = path:match("^/restore") and 64 * 1024 * 1024 or 16 * 1024 * 1024
    local exceeded = false
    socketutil:set_timeout(45, 90)
    local ok, result, status = pcall(function()
        local create = secure and TLS.create(address, caFile) or nil
        if secure and (not create or http.PROXY) then return nil, "TLS setup failed" end
        return http.request{
            url = address, method = method, headers = headers, create = create,
            source = body and ltn12.source.string(body), redirect = false,
            sink = function(chunk)
                if chunk then
                    size = size + #chunk
                    if size > limit then exceeded = true; return nil, "Response too large" end
                    chunks[#chunks + 1] = chunk
                end
                return 1
            end,
        }
    end)
    socketutil:reset_timeout()
    if exceeded then return nil, "The server response exceeds the safe size limit." end
    local code = tonumber(status)
    if not ok or not result or not code then
        local failure = tostring(ok and status or result):lower()
        if secure and (failure:find("cert", 1, true) or failure:find("tls", 1, true) or failure:find("handshake", 1, true)) then
            return nil, "Secure connection failed. Check the server certificate, hostname and Kobo clock."
        end
        return nil, "Could not reach the puzzle server. Check Wi-Fi, DNS and server address."
    end
    if code == 401 then return nil, "Server rejected the API token. Check or replace it in Settings.", code end
    if code == 403 then return nil, "Access to the puzzle server is forbidden.", code end
    if code == 429 then return nil, "Server request limit reached. Try again later.", code end
    if code >= 300 and code < 400 then return nil, "Server redirects are not supported. Enter the final URL.", code end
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
        progressSync = reply.progressSync == true, catalogOrdering = reply.catalogOrdering == true,
        metadataSync = reply.metadataSync == true, galaxiesVariantFilter = reply.galaxiesVariantFilter == true }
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
    games.titleLanguages = {}
    if type(reply.titleLanguages) == "table" then
        for _, code in ipairs(reply.titleLanguages) do
            if Puzzle.validTitleLanguage(code) then games.titleLanguages[#games.titleLanguages + 1] = code end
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

function API.request(server, method, path, payload, message, token, caFile)
    local completed, reply, err, status = Trapper:dismissableRunInSubprocess(function()
        return request(server, method, path, payload, token, caFile)
    end, message)
    if not completed then return nil, "Request cancelled." end
    return reply, err or (not reply and "The network task could not finish." or nil), status
end

return API

