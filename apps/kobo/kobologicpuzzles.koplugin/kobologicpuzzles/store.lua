local Board = require("kobologicpuzzles/board")
local Logigram = require("kobologicpuzzles/logigramboard")
local Display = require("kobologicpuzzles/displayprofile")
local Puzzle = require("kobologicpuzzles/puzzle")
local Viewport = require("kobologicpuzzles/viewport")
local JSON = require("json")
local ffiutil = require("ffi/util")
local lfs = require("libs/libkoreader-lfs")
local logger = require("logger")

local Store = {}
Store.__index = Store
Store.defaultAutosaveMinutes = 2
Store.maxAutosaveMinutes = 60
Store.targetKeys = { nonogram = "target", hashi = "hashiTarget", ["fill-a-pix"] = "fillAPixTarget", slitherlink = "slitherlinkTarget", nurikabe = "nurikabeTarget", galaxies = "galaxiesTarget",
    tents = "tentsTarget", battleships = "battleshipsTarget", ["link-a-pix"] = "linkAPixTarget",
    shikaku = "shikakuTarget", shakashaka = "shakashakaTarget", akari = "akariTarget", masyu = "masyuTarget", tapa = "tapaTarget", yajilin = "yajilinTarget", heyawake = "heyawakeTarget", fillomino = "fillominoTarget", logicgrid = "logicgridTarget" }

function Store.validAutosaveMinutes(value)
    return type(value) == "number" and value >= 1 and value <= Store.maxAutosaveMinutes and value == math.floor(value)
end

local function copy(record)
    local result = {}
    for key, value in pairs(record) do result[key] = value end
    return result
end

local function read(path)
    local file = io.open(path, "rb")
    if not file then return nil end
    local contents = file:read("*all")
    file:close()
    local ok, record = pcall(JSON.decode, contents)
    if ok and type(record) == "table" and record.format == 1 then return record, contents end
end

local function readPuzzle(path, id)
    local record = read(path)
    local rules = Puzzle.rules(id)
    if not record or not Puzzle.valid(record.puzzle) or record.puzzle.id ~= id
        or (record.marks ~= nil and (type(record.completed) ~= "boolean"
            or not rules.validMarks(record.puzzle, record.marks, record.completed))) then return end
    if record.checkpoint and not rules.validMarks(record.puzzle, record.checkpoint) then record.checkpoint = nil end
    return record
end

local function replace(source, path)
    local ok, err = os.rename(source, path)
    if ok then
        local synced, syncError = ffiutil.fsyncDirectory(path)
        if not synced then logger.warn("Kobo Logic Puzzles: could not sync the save directory", syncError) end
    end
    return ok, err
end

local function writeContents(path, contents, keepPrevious, fullSync)
    local temporary = path .. ".tmp"
    local file, err = io.open(temporary, "wb")
    if not file then return nil, err end
    local ok
    ok, err = file:write(contents)
    if ok then ok, err = file:flush() end
    if ok then ok, err = ffiutil.fsyncOpenedFile(file, fullSync) end
    local closed, closeError = file:close()
    if ok and closed then
        -- Keep the previous save in place until the new contents have been flushed.
        if keepPrevious and lfs.attributes(path, "mode") == "file" then
            ok, err = replace(path, path .. ".bak")
        end
        if ok then ok, err = replace(temporary, path) end
        if ok then return true end
    end
    os.remove(temporary)
    return nil, err or closeError or "Unable to save local data."
end

local function write(path, record, keepPrevious)
    local ok, contents = pcall(JSON.encode, record)
    if not ok then return nil, contents end
    return writeContents(path, contents, keepPrevious)
end

-- Keep independent, flushed copies of the latest settings/credential. Write
-- the mirror first so a successful commit cannot leave an older backup behind.
-- The primary is authoritative while valid; the mirror protects a missing or
-- damaged primary. Older versions only staged a .tmp file, so consider that too.
local function mirror(path, contents)
    local _, saved = read(path .. ".bak")
    if saved == contents then return true end
    return writeContents(path .. ".bak", contents, false, true)
end

local function saveDurable(path, record)
    local ok, contents = pcall(JSON.encode, record)
    if not ok then return nil, contents end
    local mirrored, err = writeContents(path .. ".bak", contents, false, true)
    if not mirrored then return nil, err end
    return writeContents(path, contents, false, true)
end

local function loadDurable(path, validate)
    local found = false
    for _, suffix in ipairs({ "", ".bak", ".tmp", ".bak.tmp" }) do
        local candidate = path .. suffix
        found = found or lfs.attributes(candidate, "mode") ~= nil
        local record, contents = read(candidate)
        if record and (not validate or validate(record)) then
            local repaired = true
            if suffix == ".tmp" then
                -- Do not truncate the only recoverable staging file.
                repaired = replace(candidate, path)
            elseif suffix ~= "" then
                repaired = writeContents(path, contents, false, true)
            end
            if not repaired then return record, "recovered", true end
            local mirrored = mirror(path, contents)
            if mirrored then
                -- A staged write left by an interrupted transaction is not
                -- newer than a valid committed primary. Remove it only once
                -- both committed copies are available.
                for _, staging in ipairs({ path .. ".tmp", path .. ".bak.tmp" }) do
                    if lfs.attributes(staging, "mode") then os.remove(staging) end
                end
            end
            return record, suffix ~= "" and "recovered" or nil, false, not mirrored
        end
    end
    return nil, found and "unreadable" or nil
end

local function validCredential(record)
    -- A cleared token is a committed tombstone, not a missing file. This
    -- prevents recovering a previously deleted token from a backup.
    if record.cleared == true then return record.origin == nil and record.token == nil end
    return type(record.origin) == "string" and record.origin:match("^https://") ~= nil
        and type(record.token) == "string" and #record.token == 64 and record.token:match("^%x+$") ~= nil
end

function Store.open(root)
    if lfs.attributes(root, "mode") ~= "directory" then
        local ok, err = lfs.mkdir(root)
        if not ok then return nil, err end
    end
    local settings, settingsRecovery, settingsBlocked, settingsBackupFailed = loadDurable(root .. "/settings.json")
    local credential, credentialRecovery, credentialBlocked, credentialBackupFailed =
        loadDurable(root .. "/server-credential.json", validCredential)
    local settingsMissing = not settings
    settings = settings or { format = 1 }
    if type(settings.server) ~= "string" then settings.server = "" end
    if type(settings.removedPuzzles) ~= "table" then settings.removedPuzzles = {} end
    if not Store.validAutosaveMinutes(settings.autosaveMinutes) then
        settings.autosaveMinutes = Store.defaultAutosaveMinutes
    end
    for game, key in pairs(Store.targetKeys) do
        local target = settings[key]
        if type(target) ~= "number" or target < 0 or target > 100 then target = game == "nonogram" and 10 or 5 end
        settings[key] = math.floor(target)
    end
    if not Puzzle.gameNames[settings.lastGame] then settings.lastGame = "nonogram" end
    settings.hashiGuides = settings.hashiGuides ~= false
    if settings.slitherlinkEndpoints ~= "circles" and settings.slitherlinkEndpoints ~= "labels" then
        settings.slitherlinkEndpoints = "off"
    end
    settings.nonogramNumbers = settings.nonogramNumbers == true
    settings.nonogramAutoTrivial = Board.trivialLineMode(settings.nonogramAutoTrivial)
    for _, key in ipairs({ "fillAutoZeros", "fillAutoMax", "fillAutoMatched" }) do
        settings[key] = settings[key] == true
    end
    for _, setting in ipairs(Logigram.assistSettings) do
        settings[setting[1]] = settings[setting[1]] == true
    end
    settings.hideSolved = settings.hideSolved == true
    local hidden = {}
    for _, game in ipairs(Puzzle.games) do
        if Puzzle.gameHidden(settings, game) then hidden[game] = true end
    end
    settings.hiddenGames = hidden
    if #Puzzle.visibleGames(settings) == 0 then settings.hiddenGames = {} end
    if Puzzle.gameHidden(settings, settings.lastGame) then settings.lastGame = Puzzle.visibleGames(settings)[1] end
    settings.batteryProtection = settings.batteryProtection ~= false
    if settings.titleLanguage ~= "original" and not Puzzle.validTitleLanguage(settings.titleLanguage) then
        settings.titleLanguage = "en"
    end
    if type(settings.titleLanguages) ~= "table" then settings.titleLanguages = { "en", "nl" } end
    settings.displayProfile = Display.normalize(settings.displayProfile)
    if type(settings.filters) ~= "table" then settings.filters = {} end
    for _, game in ipairs(Puzzle.games) do settings.filters[game] = Puzzle.filters(game, settings.filters[game]) end
    local clueLimit = settings.clueLimit
    if type(clueLimit) ~= "number" or clueLimit < 1 or clueLimit > Viewport.maxClueLimit
        or clueLimit ~= math.floor(clueLimit) then
        settings.clueLimit = Viewport.defaultClueLimit
    end
    local self = setmetatable({ root = root, records = {}, settings = settings, fallbacks = {}, unreadable = {},
        credential = credential, settingsBlocked = settingsBlocked, credentialBlocked = credentialBlocked }, Store)
    local ids = {}
    for name in lfs.dir(root) do
        local id = Puzzle.fileId(name:match("^(.*)%.bak$") or name:match("^(.*)%.tmp$") or name)
        if id and not settings.removedPuzzles[Puzzle.wireId(id)] then ids[id] = true end
    end
    for id in pairs(ids) do
        local path = root .. "/" .. id .. ".json"
        local record = readPuzzle(path, id)
        if not record then
            record = readPuzzle(path .. ".tmp", id)
            if record then
                if not replace(path .. ".tmp", path) then self.fallbacks[id] = ".tmp" end
            else
                record = readPuzzle(path .. ".bak", id)
                if record then self.fallbacks[id] = ".bak" end
            end
        end
        if record then
            self.records[id] = record
        else
            logger.warn("Kobo Logic Puzzles: cannot load local puzzle", id)
            self.unreadable[id] = true
            self.skipped = (self.skipped or 0) + 1
        end
    end
    local recovery = {}
    if settingsRecovery == "recovered" then
        recovery[#recovery + 1] = "Puzzle settings were recovered after an interrupted or damaged save."
    elseif settingsRecovery == "unreadable" or settingsMissing and (next(self.records) or self:serverCredential()) then
        recovery[#recovery + 1] = "Puzzle settings could not be recovered. Defaults are being used; your downloaded puzzles are separate."
    end
    if credentialRecovery == "recovered" and self:serverCredential() then
        recovery[#recovery + 1] = "The stored API token was recovered."
    elseif credentialRecovery == "unreadable" then
        recovery[#recovery + 1] = "The stored API token could not be recovered. You may need to enter it again."
    end
    if self.settings.server == "" and self:serverCredential() then
        recovery[#recovery + 1] = "An API token is still stored. Confirm the original server URL in Settings to use it."
    end
    if settingsBlocked or credentialBlocked then
        recovery[#recovery + 1] = "Recovered data could not be repaired on disk. Affected settings cannot be changed until the storage is writable; restart KOReader after checking it."
    elseif settingsBackupFailed or credentialBackupFailed then
        recovery[#recovery + 1] = "Could not refresh a settings backup. Check free space and storage."
    end
    if #recovery > 0 then self.recoveryNotice = table.concat(recovery, "\n\n") end
    return self
end

-- Credentials are separate from settings, puzzle records and their backups.
function Store:serverCredential()
    return self.credential and not self.credential.cleared and self.credential or nil
end

function Store:saveServerCredential(origin, token)
    if self.credentialBlocked then return nil, "The recovered API token could not be repaired on disk. Restart KOReader after checking storage." end
    local credential = { format = 1, origin = origin, token = token }
    if not validCredential(credential) then return nil, "Invalid API credential." end
    local ok, err = saveDurable(self.root .. "/server-credential.json", credential)
    if ok then self.credential = credential end
    return ok, err
end

function Store:clearServerCredential()
    if self.credentialBlocked then return nil, "The recovered API token could not be repaired on disk. Restart KOReader after checking storage." end
    -- Persist the cleared state in both copies rather than leaving a
    -- recoverable copy of a token the user explicitly removed.
    local cleared = { format = 1, cleared = true }
    local ok, err = saveDurable(self.root .. "/server-credential.json", cleared)
    if ok then self.credential = cleared end
    return ok, err
end

function Store:updateSettings(patch)
    for _, setting in ipairs(Logigram.assistSettings) do
        local v=patch[setting[1]]
        if v~=nil and type(v)~="boolean" then return nil,"Invalid Logic Grid assist." end
    end
    if patch.displayProfile ~= nil and Display.normalize(patch.displayProfile) ~= patch.displayProfile then
        return nil, "Invalid display profile."
    end
    if patch.nonogramAutoTrivial ~= nil and Board.trivialLineMode(patch.nonogramAutoTrivial) ~= patch.nonogramAutoTrivial then
        return nil, "Invalid trivial-line mode."
    end
    local settings = copy(self.settings)
    local changed = false
    for key, value in pairs(patch) do
        if settings[key] ~= value then
            settings[key] = value
            changed = true
        end
    end
    if patch.hiddenGames ~= nil then
        if type(patch.hiddenGames) ~= "table" or #Puzzle.visibleGames(settings) == 0 then
            return nil, "Keep at least one puzzle type visible."
        end
        for game, hidden in pairs(patch.hiddenGames) do
            if not Puzzle.gameNames[game] or type(hidden) ~= "boolean" then return nil, "Invalid puzzle type." end
        end
        if Puzzle.gameHidden(settings, settings.lastGame) then settings.lastGame = Puzzle.visibleGames(settings)[1] end
    end
    if not changed then return true end
    if self.settingsBlocked then return nil, "Recovered settings could not be repaired on disk. Restart KOReader after checking storage." end
    local ok, err = saveDurable(self.root .. "/settings.json", settings)
    if ok then self.settings = settings end
    return ok, err
end

function Store:save(record)
    local id = record.puzzle.id
    if not Puzzle.isId(id) then return nil, "Invalid local puzzle ID." end
    local path = self.root .. "/" .. id .. ".json"
    local fallback = self.fallbacks[id]
    if fallback == ".tmp" then
        -- Preserve the recovered save until it can be moved out of the staging file.
        local ok, err = replace(path .. ".tmp", path)
        if not ok then return nil, err end
        self.fallbacks[id], fallback = nil, nil
    end
    local previous = self.records[id]
    local keepPrevious = not fallback and previous and (previous.marks or previous.checkpoint)
    local ok, err = write(path, record, keepPrevious)
    if ok then
        self.records[id] = record
        self.fallbacks[id], self.unreadable[id] = nil, nil
    end
    return ok, err
end

function Store:download(puzzle)
    if not Puzzle.valid(puzzle) then return nil, "The server returned an invalid puzzle definition." end
    if self.records[puzzle.id] then return true end
    local ok, err = self:save({ format = 1, puzzle = puzzle })
    if not ok then return nil, err end
    return self:allowDownload(puzzle.id)
end

function Store.progressKey(record)
    return record.progressKey or record.puzzle.progressKey
end

function Store:delete(id)
    local record = self.records[id]
    if not record then return true end
    local removed = copy(self.settings.removedPuzzles)
    removed[Puzzle.wireId(id)] = Store.progressKey(record) or true
    local patch = { removedPuzzles = removed }
    if self.settings.lastPlayedId == id then patch.lastPlayedId = false end
    local ok, err = self:updateSettings(patch)
    if not ok then return nil, err end
    self.records[id], self.fallbacks[id], self.unreadable[id] = nil, nil, nil
    local problem
    for _, suffix in ipairs({ ".bak", ".tmp", "" }) do
        local path = self.root .. "/" .. id .. ".json" .. suffix
        if lfs.attributes(path, "mode") then
            ok, err = os.remove(path)
            if not ok then problem = err end
        end
    end
    if problem then return nil, problem end
    return true
end

function Store:allowDownload(id)
    local wireId = Puzzle.wireId(id)
    if not self.settings.removedPuzzles[wireId] then return true end
    local removed = copy(self.settings.removedPuzzles)
    removed[wireId] = nil
    return self:updateSettings({ removedPuzzles = removed })
end

function Store:removedOutsideFilter(puzzle, key)
    local wireId = Puzzle.wireId(puzzle.id)
    for id, removedKey in pairs(self.settings.removedPuzzles) do
        if id == wireId or key == removedKey then
            local game = Puzzle.game(puzzle.id)
            return not Puzzle.filterMatcher(game, self.settings.filters[game])(puzzle)
        end
    end
    return false
end

function Store:restore(puzzle, progress)
    local existing = self.records[puzzle.id]
    if existing and existing.marks then return true end
    local record = existing and copy(existing) or { format = 1 }
    record.puzzle, record.marks, record.completed = puzzle, progress.marks, progress.completed
    record.metadataFingerprint = nil
    if record.checkpoint and not Puzzle.rules(puzzle.id).validMarks(puzzle, record.checkpoint) then record.checkpoint = nil end
    local ok, err = self:save(record)
    if not ok then return nil, err end
    return self:allowDownload(puzzle.id)
end

function Store:applyProgress(id, key, progress, puzzle)
    local existing = self.records[id]
    if not existing and not progress then return true end
    local record = existing and copy(existing) or { format = 1, puzzle = puzzle }
    local puzzleKey = record.puzzle.progressKey
    if progress and (puzzleKey and puzzleKey ~= key
        or not Puzzle.rules(id).validMarks(record.puzzle, progress.marks, progress.completed)) then
        return nil, "The server returned progress for a different puzzle layout."
    end
    record.progressKey = key
    local revision = progress and progress.revision
    if record.dirty and record.revision ~= revision
        and (not progress or record.marks ~= progress.marks or record.completed ~= progress.completed) then
        if existing.syncConflict and existing.syncConflict.revision == revision and existing.progressKey == key then
            return true
        end
        record.syncConflict = progress or { missing = true }
    elseif progress and (not record.dirty or record.marks == progress.marks and record.completed == progress.completed) then
        if existing and existing.progressKey == key and existing.revision == revision
            and not existing.dirty and not existing.syncConflict then return true end
        record.revision, record.marks, record.completed = revision, progress.marks, progress.completed
        record.dirty, record.syncConflict = nil, nil
    else
        record.syncConflict = nil
        if existing.progressKey == key and not existing.syncConflict then return true end
    end
    local ok, err = self:save(record)
    if not ok then return nil, err end
    ok, err = self:allowDownload(id)
    if not ok then return nil, err end
    if record.syncConflict then return true end
    if not existing or not existing.marks then return progress and "restored" or true end
    if existing.marks ~= record.marks or existing.completed ~= record.completed then return "updated" end
    return true
end

function Store:resolveProgress(id, keepLocal)
    local existing = self.records[id]
    if not existing or not existing.syncConflict then return true end
    local record = copy(existing)
    local server = record.syncConflict
    record.revision, record.syncConflict = server.revision, nil
    if not keepLocal then
        record.marks, record.completed, record.dirty = server.marks, server.completed, nil
    end
    return self:save(record)
end

function Store:saveCheckpoint(board)
    local current = self.records[board.puzzle.id]
    local marks = board:marks()
    if current.checkpoint == marks then return true end
    local record = copy(current)
    record.checkpoint = marks
    return self:save(record)
end

function Store:saveSolution(id, solution)
    local record = copy(self.records[id])
    record.puzzle = copy(record.puzzle)
    record.puzzle.solution = solution
    return self:save(record)
end

function Store.validMetadataFingerprint(value)
    return type(value) == "string" and #value == 64 and not value:find("[^0-9a-f]")
end

function Store:saveMetadata(id, metadata, fingerprint)
    local current = self.records[id]
    local previous = current.puzzle.metadata
    local function equal(left, right)
        if left == right then return true end
        if type(left) ~= "table" or type(right) ~= "table" then return false end
        for key, value in pairs(left) do if not equal(value, right[key]) then return false end end
        for key in pairs(right) do if left[key] == nil then return false end end
        return true
    end

    -- Store translations separately from ratings/attribution. A metadata-only
    -- refresh from an older server must not erase already downloaded titles.
    local translations = current.puzzle.titleTranslations
    local values = {}
    local function merge(entry)
        if type(entry) ~= "table" or entry.original ~= current.puzzle.title or type(entry.values) ~= "table" then return end
        for language, value in pairs(entry.values) do
            if Puzzle.validTitleLanguage(language) and type(value) == "string" and #value > 0 then values[language] = value end
        end
    end
    merge(translations)
    if type(previous) == "table" then merge(previous.titleTranslations) end
    merge(metadata.titleTranslations)
    if next(values) then translations = { original = current.puzzle.title, values = values } end

    if metadata.titleTranslations ~= nil then
        metadata = copy(metadata)
        metadata.titleTranslations = nil
        -- A server may have cached a title but have no ratings for this ID.
        if not next(metadata) then metadata = previous end
    end
    if type(metadata) == "table" and metadata.titleTranslations ~= nil then
        metadata = copy(metadata)
        metadata.titleTranslations = nil
    end
    -- A fingerprint certifies only the metadata saved in the same atomic record.
    -- Legacy refreshes invalidate it; failed writes leave the previous pair intact.
    if equal(previous, metadata) and equal(current.puzzle.titleTranslations, translations)
        and current.metadataFingerprint == fingerprint then return true end
    local record = copy(current)
    record.puzzle = copy(record.puzzle)
    record.puzzle.metadata = metadata
    record.puzzle.titleTranslations = translations
    record.metadataFingerprint = fingerprint
    return self:save(record)
end

function Store:saveGame(board, view, changed)
    local current = self.records[board.puzzle.id]
    local record = copy(current)
    record.row, record.column, record.zoom = view.row, view.column, view.zoom
    if changed then
        local marks, completed = board:marks(), board:isComplete()
        if current.marks ~= marks or current.completed ~= completed then
            record.marks, record.completed, record.dirty = marks, completed, true
        end
    end
    if record.marks == current.marks and record.completed == current.completed and record.row == current.row
        and record.column == current.column and record.zoom == current.zoom then return true end
    return self:save(record)
end

function Store:acknowledge(upload, key, revision)
    local record = self.records[upload.puzzleId]
    if not record or not record.dirty then return true end
    local saved = copy(record)
    if key then saved.progressKey, saved.revision, saved.syncConflict = key, revision, nil end
    if record.marks == upload.marks and record.completed == upload.completed then
        saved.dirty = nil
    elseif not key then
        return true
    end
    return self:save(saved)
end

function Store:list(game)
    local records = {}
    for id, record in pairs(self.records) do
        if not game or Puzzle.game(id) == game then records[#records + 1] = record end
    end
    local function rank(record)
        if record.completed then return 3 end
        return record.marks and 1 or 2
    end
    table.sort(records, function(a, b)
        local aRank, bRank = rank(a), rank(b)
        if aRank ~= bRank then return aRank < bRank end
        if type(a.puzzle.id) ~= type(b.puzzle.id) then return type(a.puzzle.id) == "number" end
        return a.puzzle.id > b.puzzle.id
    end)
    return records
end

function Store:target(game) return self.settings[Store.targetKeys[game]] end

function Store:setFilters(game, value)
    local filters = copy(self.settings.filters)
    filters[game] = Puzzle.filters(game, value)
    return self:updateSettings({ filters = filters })
end

function Store:hasGame(game)
    for id in pairs(self.records) do if Puzzle.game(id) == game then return true end end
    return false
end

return Store
