local Puzzle = require("kobologicpuzzles/puzzle")

local Sync = {}
local Store = require("kobologicpuzzles/store")

local function serverSupports(record, games)
    local puzzle = record.puzzle
    local game = Puzzle.game(puzzle.id)
    if not games[game] then return false end
    if games.extraCollections then return true end
    if game == "nonogram" then return type(puzzle.id) == "number" end
    local metadata = puzzle.metadata
    return game ~= "hashi" or type(metadata) ~= "table"
        or metadata.sourceKind ~= "collection" and (metadata.source == nil or metadata.source == "bridges")
end

local function requestBackups(request, extraCollections, game)
    local path = game and "/restore?game=" .. game or "/restore"
    if extraCollections then path = path .. (game and "&" or "?") .. "includeCollections=true" end
    return request("GET", path, nil, "Looking for backed-up progress…")
end

function Sync.findBackup(request, id, extraCollections)
    local saved, err = requestBackups(request, extraCollections, Puzzle.game(id))
    if not saved then return nil, err end
    local wireId = Puzzle.wireId(id)
    local backup
    for _, entry in ipairs(saved) do
        local wire = type(entry) == "table" and entry.puzzle
        if type(wire) == "table" and wire.id == wireId then
            local puzzle = Puzzle.fromWire(wire)
            local progress = puzzle and Puzzle.decodeProgress(puzzle, entry.progress)
            if not progress or backup then return nil, "The server returned a malformed backup." end
            backup = { puzzle = puzzle, progress = progress }
        end
    end
    if not backup then return nil, "No backup for this puzzle was found. Refresh the server catalog and try again." end
    return backup
end

function Sync.restore(store, request, extraCollections, retry)
    local supportedGames = table.concat(Puzzle.visibleGames(store.settings), ",") .. (extraCollections and ":collections" or "")
    if not retry and store.settings.restoredV2Server == store.settings.server
        and store.settings.restoredV2Games == supportedGames then return 0 end
    local saved, err = requestBackups(request, extraCollections)
    if not saved then return nil, err end
    local records, seen = {}, {}
    for _, entry in ipairs(saved) do
        local wire = type(entry) == "table" and entry.puzzle
        if type(wire) ~= "table" or type(wire.game) ~= "string" or wire.game == "" then
            return nil, "The server returned a malformed backup."
        end
        if Puzzle.gameNames[wire.game] then
            local puzzle = Puzzle.fromWire(wire)
            local progress = puzzle and Puzzle.decodeProgress(puzzle, entry.progress)
            if not progress or seen[puzzle.id] then
                return nil, "The server returned a malformed backup."
            end
            seen[puzzle.id] = true
            records[#records + 1] = { puzzle = puzzle, progress = progress }
        end
    end
    local restored, latest = 0, store.settings.lastBackup
    for _, entry in ipairs(records) do
        local previous = store.records[entry.puzzle.id]
        if previous or (not Puzzle.gameHidden(store.settings, Puzzle.game(entry.puzzle.id)) and not store:removedOutsideFilter(entry.puzzle, entry.puzzle.progressKey)) then
            local ok, restoreError = store:restore(entry.puzzle, entry.progress)
            if not ok then return nil, restoreError end
            if not previous or not previous.marks then restored = restored + 1 end
        end
        local timestamp = entry.progress.backedUpAt
        if type(timestamp) == "string" and (type(latest) ~= "string" or timestamp > latest) then
            latest = timestamp
        end
    end
    local ok, saveError = store:updateSettings({ restoredV2Server = store.settings.server,
        restoredV2Games = supportedGames, lastBackup = latest })
    if not ok then return nil, saveError end
    return restored
end

local function validRevision(value)
    return type(value) == "string" and #value == 32 and not value:find("[^0-9a-f]")
end

local function validKey(value)
    return type(value) == "string" and #value > 0 and #value <= 120
end

local function readProgress(request, ids, includePuzzle)
    local boards, remaining = {}, {}
    for _, id in ipairs(ids) do
        local wireId = Puzzle.wireId(id)
        remaining[wireId] = true
        boards[#boards + 1] = { puzzleId = wireId, includePuzzle = includePuzzle }
    end
    local reply, err = request("POST", "/progress/read", { boards = boards }, "Downloading puzzle progress…")
    if not reply then return nil, err end
    if type(reply.boards) ~= "table" or #reply.boards ~= #boards then
        return nil, "The server returned an invalid progress list."
    end
    for _, entry in ipairs(reply.boards) do
        if type(entry) ~= "table" or not remaining[entry.puzzleId] or not validKey(entry.progressKey)
            or entry.progress ~= nil and (type(entry.progress) ~= "table" or not validRevision(entry.progress.revision)) then
            return nil, "The server returned invalid puzzle progress."
        end
        remaining[entry.puzzleId] = nil
    end
    return reply.boards
end

function Sync.findProgress(request, id)
    local entries, err = readProgress(request, { id }, true)
    if not entries then return nil, err end
    local entry = entries[1]
    local puzzle = Puzzle.fromWire(entry.puzzle)
    if not puzzle or puzzle.id ~= id then return nil, "This puzzle is unavailable on the server." end
    local progress = entry.progress and Puzzle.decodeProgress(puzzle, entry.progress)
    if entry.progress and not progress then return nil, "The server returned invalid puzzle progress." end
    return { puzzle = puzzle, progress = progress, progressKey = entry.progressKey }
end

local function applyEntries(store, entries, result)
    local latest = store.settings.lastBackup
    for _, entry in ipairs(entries) do
        local id = Puzzle.localId(entry.puzzleId)
        local existing = store.records[id]
        local puzzle = existing and existing.puzzle or Puzzle.fromWire(entry.puzzle)
        if entry.progress and (not puzzle or puzzle.id ~= id) then
            return nil, "The server returned progress without its puzzle definition."
        end
        if existing or entry.progress and not store:removedOutsideFilter(puzzle, entry.progressKey) then
            local progress = entry.progress and Puzzle.decodeProgress(puzzle, entry.progress)
            if entry.progress and not progress then return nil, "The server returned invalid puzzle progress." end
            local applied, err = store:applyProgress(id, entry.progressKey, progress, puzzle)
            if not applied then return nil, err end
            if applied == "restored" or applied == "updated" then result[applied] = result[applied] + 1 end
            if progress and type(progress.backedUpAt) == "string" and
                (type(latest) ~= "string" or latest < progress.backedUpAt) then
                latest = progress.backedUpAt
            end
        end
    end
    return store:updateSettings({ lastBackup = latest })
end

local function readBatches(request, ids, includePuzzle, apply)
    local size = includePuzzle and 5 or 100
    for first = 1, #ids, size do
        local batch = {}
        for i = first, math.min(first + size - 1, #ids) do batch[#batch + 1] = ids[i] end
        local entries, err = readProgress(request, batch, includePuzzle)
        if not entries then return nil, err end
        local ok, applyError = apply(entries)
        if not ok then return nil, applyError end
    end
    return true
end

local function pullProgress(store, request, result)
    local reply, err = request("GET", "/progress", nil, "Checking progress across devices…")
    if not reply then return nil, err end
    if type(reply.boards) ~= "table" then return nil, "The server returned an invalid progress list." end
    local byKey, byId = {}, {}
    for _, entry in ipairs(reply.boards) do
        if type(entry) ~= "table" or type(entry.puzzleId) ~= "string" or not validRevision(entry.revision)
            or not validKey(entry.progressKey) or byKey[entry.progressKey] or byId[entry.puzzleId] then
            return nil, "The server returned an invalid progress list."
        end
        byId[entry.puzzleId], byKey[entry.progressKey] = entry, entry
    end

    local removed = {}
    for wireId, key in pairs(store.settings.removedPuzzles) do
        local id = key == true and Puzzle.localId(wireId)
        if id then removed[#removed + 1] = id end
    end
    local ok, readError = readBatches(request, removed, false, function(entries)
        local updated = {}
        for id, key in pairs(store.settings.removedPuzzles) do updated[id] = key end
        for _, entry in ipairs(entries) do updated[entry.puzzleId] = entry.progressKey end
        return store:updateSettings({ removedPuzzles = updated })
    end)
    if not ok then return nil, readError end

    local localIds = {}
    for _, record in ipairs(store:list()) do
        local id = record.puzzle.id
        local key = Store.progressKey(record)
        local remote = byKey[key] or byId[Puzzle.wireId(id)]
        if not key or remote and record.revision ~= remote.revision
            or not remote and record.dirty and record.revision or record.syncConflict then
            localIds[#localIds + 1] = id
        end
    end
    local function apply(entries) return applyEntries(store, entries, result) end
    ok, readError = readBatches(request, localIds, false, apply)
    if not ok then return nil, readError end

    local present = {}
    for _, record in ipairs(store:list()) do
        present[Store.progressKey(record) or Puzzle.wireId(record.puzzle.id)] = true
    end
    local missing = {}
    for _, entry in ipairs(reply.boards) do
        local id = Puzzle.localId(entry.puzzleId)
        if id and not Puzzle.gameHidden(store.settings, Puzzle.game(id)) and not store.records[id] and not present[entry.progressKey] then
            missing[#missing + 1] = id
        end
    end
    return readBatches(request, missing, true, apply)
end

local function topUp(store, request, game, result, games, metadataSession)
    local target = store:target(game)
    if target == 0 then
        result.shortfalls[game] = 0
        return true
    end
    local filters = store.settings.filters[game]
    local order = Puzzle.order(filters)
    if order ~= "newest" and not games.catalogOrdering then
        return nil, "Update the home server to use the selected puzzle order."
    end
    if game == "galaxies" and filters.variant and not games.galaxiesVariantFilter then
        return nil, Puzzle.galaxiesVariantFilterMessage
    end
    local parameters, advanced = Puzzle.filterParameters(filters)
    if advanced and not games.advancedFilters then return nil, Puzzle.advancedFilterMessage end

    local cached, excluded, matching, known = {}, {}, 0, {}
    local records = store:list(game)
    if game == "nonogram" and (filters.difficulty or filters.solvability) then
        -- WebPBN ratings can change between downloads.
        local unstarted = {}
        for _, record in ipairs(records) do
            if not record.marks and serverSupports(record, games) then unstarted[#unstarted + 1] = record end
        end
        local ok, err = Sync.refreshMetadata(store, request, unstarted, metadataSession)
        if not ok then return nil, err end
        records = store:list(game)
    end
    local matches = Puzzle.filterMatcher(game, filters)
    local played, included = {}, {}
    for _, record in ipairs(records) do
        if record.marks then played[Store.progressKey(record) or Puzzle.wireId(record.puzzle.id)] = true end
    end
    for _, record in ipairs(records) do
        local puzzle = record.puzzle
        if serverSupports(record, games) then
            local key = Store.progressKey(record) or Puzzle.wireId(puzzle.id)
            if not played[key] and not included[key] and matches(puzzle) then
                matching = matching + 1
                if #cached < 100 then cached[#cached + 1] = Puzzle.wireId(puzzle.id) end
                included[key] = true
            end
            known[key] = true
        end
    end
    for _, record in ipairs(records) do
        local key = Store.progressKey(record) or Puzzle.wireId(record.puzzle.id)
        if #excluded < 1000 and not included[key] and serverSupports(record, games) then
            excluded[#excluded + 1] = Puzzle.wireId(record.puzzle.id)
        end
    end

    -- Uncached GrandGames Fill-a-Pix boards are fetched serially by the server.
    local batchSize = game == "fill-a-pix" and 5 or 15
    while matching < target do
        local payload = { game = game, targetCount = math.min(target, matching + batchSize),
            cachedUnstartedPuzzleIds = cached, excludedPuzzleIds = excluded }
        if games.catalogOrdering then payload.order = order end
        if games.extraCollections and (game == "nonogram" or game == "hashi") then payload.includeCollections = true end
        for key, value in pairs(parameters) do payload[key] = value end
        local reply, err = request("POST", "/offline-queue", payload, "Downloading " .. Puzzle.gameNames[game] .. " puzzles…")
        if not reply then return nil, err end
        if type(reply.puzzles) ~= "table" or type(reply.remaining) ~= "number" or reply.remaining < 0
            or reply.remaining ~= math.floor(reply.remaining) or #reply.puzzles + reply.remaining > payload.targetCount then
            return nil, "The server returned an invalid offline queue."
        end

        local entries, seen = {}, {}
        for _, wire in ipairs(reply.puzzles) do
            local puzzle = Puzzle.fromWire(wire)
            if not puzzle or Puzzle.game(puzzle.id) ~= game or seen[puzzle.id] or not matches(puzzle) then
                return nil, "The server returned an invalid puzzle for this queue."
            end
            seen[puzzle.id] = true
            entries[#entries + 1] = puzzle
        end

        local added = 0
        for _, puzzle in ipairs(entries) do
            local key = puzzle.progressKey or Puzzle.wireId(puzzle.id)
            if matching + added < target and not store.records[puzzle.id] and not known[key] then
                local ok, downloadError = store:download(puzzle)
                if not ok then return nil, downloadError end
                known[key] = true
                if metadataSession then metadataSession.checked[puzzle.id] = true end
                added = added + 1
                result.added = result.added + 1
                cached[#cached + 1] = Puzzle.wireId(puzzle.id)
            end
        end
        matching = matching + added
        if added == 0 or reply.remaining > 0 then break end
    end
    result.shortfalls[game] = math.max(0, target - matching)
    return true
end

local function acknowledgeBatch(store, request, batch, receipt, result)
    if type(receipt.boards) ~= "table" or #receipt.boards ~= #batch then
        return nil, "The server did not acknowledge each progress upload."
    end
    local byId, latest = {}, {}
    for _, upload in ipairs(batch) do byId[Puzzle.wireId(upload.puzzleId)] = upload end
    local accepted = 0
    for _, item in ipairs(receipt.boards) do
        local upload = type(item) == "table" and byId[item.puzzleId]
        if not upload or not validKey(item.progressKey)
            or item.status ~= "saved" and item.status ~= "unchanged" and item.status ~= "conflict"
            or (item.status ~= "conflict" or item.revision ~= nil) and not validRevision(item.revision) then
            return nil, "The server returned an invalid progress receipt."
        end
        byId[item.puzzleId] = nil
        latest[item.progressKey] = item.revision or false
        if item.status ~= "conflict" then accepted = accepted + 1 end
    end
    if receipt.savedCount ~= accepted or accepted > 0 and type(receipt.backedUpAt) ~= "string" then
        return nil, "The server returned an invalid progress receipt."
    end
    for _, upload in ipairs(batch) do byId[Puzzle.wireId(upload.puzzleId)] = upload end
    local needsRead = {}
    for _, item in ipairs(receipt.boards) do
        local upload = byId[item.puzzleId]
        if item.status == "conflict" then
            needsRead[upload.puzzleId] = true
        else
            local ok, err = store:acknowledge(upload, item.progressKey, item.revision)
            if not ok then return nil, err end
            result.backedUp = result.backedUp + 1
        end
    end
    local followup = {}
    for _, record in ipairs(store:list()) do
        local revision = latest[Store.progressKey(record)]
        if needsRead[record.puzzle.id] or revision and revision ~= record.revision then
            followup[#followup + 1] = record.puzzle.id
        end
    end
    if accepted > 0 then
        local ok, err = store:updateSettings({ lastBackup = receipt.backedUpAt })
        if not ok then return nil, err end
    end
    return readBatches(request, followup, false, function(entries) return applyEntries(store, entries, result) end)
end

function Sync.run(store, request, games, metadataSession)
    local result = { restored = 0, updated = 0, backedUp = 0, added = 0, pending = 0, shortfalls = {} }
    if games.progressSync then
        local ok, err = pullProgress(store, request, result)
        if not ok then return result, err end
    else
        local restored, restoreError = Sync.restore(store, request, games.extraCollections, next(store.unreadable) ~= nil)
        if not restored then return result, restoreError end
        result.restored = restored
    end

    local dirty = {}
    for _, record in ipairs(store:list()) do
        if record.marks and record.dirty and not record.syncConflict then
            if serverSupports(record, games) then
                dirty[#dirty + 1] = { puzzleId = record.puzzle.id, marks = record.marks, completed = record.completed,
                    baseRevision = games.progressSync and record.revision or nil }
            else
                result.pending = result.pending + 1
            end
        end
    end

    for first = 1, #dirty, 100 do
        local batch, encoded = {}, {}
        for i = first, math.min(first + 99, #dirty) do
            batch[#batch + 1] = dirty[i]
            encoded[#encoded + 1] = Puzzle.encodeProgress(dirty[i])
        end
        local receipt, err = request("POST", "/progress", { schemaVersion = 1, boards = encoded }, "Backing up puzzle progress…")
        if not receipt then return result, err end
        if games.progressSync then
            local ok, saveError = acknowledgeBatch(store, request, batch, receipt, result)
            if not ok then return result, saveError end
        else
            if receipt.savedCount ~= #batch or type(receipt.backedUpAt) ~= "string" then
                return result, "The server did not acknowledge the progress backup."
            end
            local ok, saveError = store:updateSettings({ lastBackup = receipt.backedUpAt })
            if not ok then return result, saveError end
            result.backedUp = result.backedUp + #batch
            for _, upload in ipairs(batch) do
                ok, saveError = store:acknowledge(upload)
                if not ok then return result, saveError end
            end
        end
    end

    local queueError
    for _, game in ipairs(Puzzle.games) do
        if games[game] and not Puzzle.gameHidden(store.settings, game) then
            local _, err = topUp(store, request, game, result, games, metadataSession)
            if err and not queueError then queueError = err end
        end
    end
    return result, queueError
end

-- The server accepts up to 100 IDs, but hash-based IDs can make a request
-- line exceed the HTTP server/proxy limit well before reaching that count.
local metadataPath = "/puzzles/metadata?"
local maxMetadataPathBytes = 3500

local function metadataMessage(last, total)
    return string.format("Updating puzzle metadata… (%d/%d)", last, total)
end

local function refreshMetadataBatch(store, request, ids, first, last, total, checked)
    local query = {}
    for i = first, last do query[#query + 1] = "id=" .. Puzzle.wireId(ids[i]) end
    local reply, err, status = request("GET", metadataPath .. table.concat(query, "&"),
        nil, metadataMessage(last, total))
    if not reply then
        if status == 414 and first < last then
            local middle = math.floor((first + last) / 2)
            local ok, splitError = refreshMetadataBatch(store, request, ids, first, middle, total, checked)
            if not ok then return nil, splitError end
            return refreshMetadataBatch(store, request, ids, middle + 1, last, total, checked)
        end
        return nil, err
    end
    for i = first, last do
        local id = ids[i]
        local metadata = reply[Puzzle.wireId(id)]
        if type(metadata) == "table" then
            local ok, saveError = store:saveMetadata(id, metadata)
            if not ok then return nil, saveError end
        end
        checked[id] = true
    end
    return true
end

local function refreshConditionalBatch(store, request, ids, first, last, total, checked)
    local versions, localIds = {}, {}
    for i = first, last do
        local id = ids[i]
        local fingerprint = store.records[id].metadataFingerprint
        local wireId = Puzzle.wireId(id)
        versions[wireId] = Store.validMetadataFingerprint(fingerprint) and fingerprint or ""
        localIds[wireId] = id
    end
    local reply, err, status = request("POST", "/puzzles/metadata", { versions = versions }, metadataMessage(last, total))
    if not reply then return nil, err, status end
    local invalid = "The server returned an invalid metadata response."
    if type(reply.records) ~= "table" then return nil, invalid end
    -- Validate every receipt before writing any. Missing records are explicit,
    -- and unchanged receipts must match a fingerprint we actually supplied.
    for wireId, entry in pairs(reply.records) do
        if not localIds[wireId] or type(entry) ~= "table" then return nil, invalid end
    end
    for wireId, known in pairs(versions) do
        local entry = reply.records[wireId]
        if not entry or (entry.status == "changed" and
            (not Store.validMetadataFingerprint(entry.fingerprint) or type(entry.metadata) ~= "table"))
            or (entry.status == "unchanged" and
                (known == "" or entry.fingerprint ~= known or entry.metadata ~= nil))
            or (entry.status == "missing" and (entry.fingerprint ~= nil or entry.metadata ~= nil))
            or (entry.status ~= "changed" and entry.status ~= "unchanged" and entry.status ~= "missing") then
            return nil, invalid
        end
    end
    for i = first, last do
        local id = ids[i]
        local entry = reply.records[Puzzle.wireId(id)]
        if entry.status == "changed" then
            local ok, saveError = store:saveMetadata(id, entry.metadata, entry.fingerprint)
            if not ok then return nil, saveError end
        end
        checked[id] = true
    end
    return true
end

function Sync.refreshMetadata(store, request, records, session)
    records = records or store:list()
    session = session or { checked = {} }
    local ids, seen = {}, {}
    for _, record in ipairs(records) do
        local id = record.puzzle.id
        if not record.completed and not session.checked[id] and not seen[id] then
            ids[#ids + 1], seen[id] = id, true
        end
    end
    local first = 1
    if session.conditional then
        while first <= #ids do
            local last = math.min(first + 199, #ids)
            local ok, err, status = refreshConditionalBatch(store, request, ids, first, last, #ids, session.checked)
            if not ok then
                -- Older reverse proxy allowlists can reject POST even when
                -- the server advertises support. Never mask auth/network errors.
                if status ~= 404 and status ~= 405 then return nil, err end
                session.conditional = false
                break
            end
            first = last + 1
        end
    end
    while first <= #ids do
        local last, bytes = first - 1, #metadataPath
        while last < #ids and last - first + 1 < 100 do
            local added = #"id=" + #Puzzle.wireId(ids[last + 1]) + (last >= first and 1 or 0)
            if last >= first and bytes + added > maxMetadataPathBytes then break end
            last, bytes = last + 1, bytes + added
        end
        local ok, err = refreshMetadataBatch(store, request, ids, first, last, #ids, session.checked)
        if not ok then return nil, err end
        first = last + 1
    end
    return true
end

return Sync
