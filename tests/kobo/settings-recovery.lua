-- Run with the KOReader runtime and a fresh test directory.
local root = assert(...)
local Store = require("kobologicpuzzles/store")
local JSON = require("json")
local lfs = require("libs/libkoreader-lfs")

local function write(path, contents)
    local file = assert(io.open(path, "wb"))
    assert(file:write(contents))
    assert(file:close())
end

local function read(path)
    local file = assert(io.open(path, "rb"))
    local contents = file:read("*all")
    assert(file:close())
    return contents
end

local function corrupt(path) write(path, "{") end
local function newFolder(name)
    local path = root .. "/" .. name
    assert(Store.open(path))
    return path
end

local server = "https://puzzles.example.test/subpath"
local origin = "https://puzzles.example.test"
local token, rival = string.rep("a", 64), string.rep("b", 64)
local legacy = { format = 1, server = server, target = 17, hideSolved = true, fillAutoZeros = true }
local auth = { format = 1, origin = origin, token = token }
local path = newFolder("settings-backup")
local settings, credential = path .. "/settings.json", path .. "/server-credential.json"

-- Upgrade a legacy installation without backups. Both current copies must
-- be protected before the first settings change.
write(settings, JSON.encode(legacy))
write(credential, JSON.encode(auth))
local store = assert(Store.open(path))
assert(store.settings.server == server and store:serverCredential().token == token)
assert(read(settings .. ".bak") == read(settings))
assert(read(credential .. ".bak") == read(credential))
assert(store:updateSettings({ target = 33, fillAutoMax = true }))
assert(store:setFilters("nonogram", { width = 25 }))
assert(read(settings .. ".bak") == read(settings))
assert(store:saveServerCredential(origin, rival))
assert(read(credential .. ".bak") == read(credential))

local puzzle = { id = 1, title = "Recovery", author = "Test", width = 2, height = 2,
    rowClues = {{1},{1}}, columnClues = {{1},{1}} }
assert(store:restore(puzzle, { marks = "#...", completed = false }))
local puzzlePath = path .. "/1.json"
local originalPuzzle = read(puzzlePath)

-- Simulate both a missing primary and a partially written/corrupt primary.
assert(os.remove(settings))
corrupt(credential)
store = assert(Store.open(path))
assert(store.recoveryNotice and store.settings.server == server and store.settings.target == 33)
assert(store.settings.hideSolved and store.settings.fillAutoZeros and store.settings.fillAutoMax)
assert(store:serverCredential().token == rival and not store.recoveryNotice:find(rival, 1, true))
assert(store.records[1].marks == "#..." and read(puzzlePath) == originalPuzzle)
assert(read(settings .. ".bak") == read(settings))
assert(read(credential .. ".bak") == read(credential))

-- The primary wins if an interruption occurred before committing a newer
-- mirror or staged write. Restore the matching current mirror and discard
-- stale staging files, instead of unexpectedly adopting an uncommitted URL.
write(settings .. ".bak", JSON.encode({ format = 1, server = "https://other.example.test" }))
write(settings .. ".tmp", JSON.encode({ format = 1, target = 0 }))
write(credential .. ".bak", JSON.encode(auth))
write(credential .. ".bak.tmp", JSON.encode(auth))
store = assert(Store.open(path))
assert(store.settings.server == server and store.settings.target == 33 and store:serverCredential().token == rival)
assert(read(settings .. ".bak") == read(settings) and read(credential .. ".bak") == read(credential))
assert(not lfs.attributes(settings .. ".tmp") and not lfs.attributes(credential .. ".bak.tmp"))

-- Explicit removal is durable and never falls back to the previously
-- configured token even after loss of the primary.
assert(store:clearServerCredential())
assert(not store:serverCredential())
for _, suffix in ipairs({ "", ".bak" }) do assert(not read(credential .. suffix):find(rival, 1, true)) end
corrupt(credential)
store = assert(Store.open(path))
assert(not store:serverCredential())
assert(read(credential) == read(credential .. ".bak"))
assert(store:saveServerCredential(origin, token))
assert(store:saveServerCredential(origin, rival))
corrupt(credential)
store = assert(Store.open(path))
assert(store:serverCredential().token == rival, "Recovered a superseded API token")

-- An older version had only .tmp recovery files. Handle these for both
-- settings and credentials even if the primary is corrupt or missing.
local staging = newFolder("legacy-staging")
local stagedSettings, stagedCredential = staging .. "/settings.json", staging .. "/server-credential.json"
corrupt(stagedSettings)
write(stagedSettings .. ".tmp", JSON.encode(legacy))
write(stagedCredential .. ".tmp", JSON.encode(auth))
store = assert(Store.open(staging))
assert(store.settings.server == server and store:serverCredential().token == token)
assert(read(stagedSettings) == read(stagedSettings .. ".bak"))
assert(read(stagedCredential) == read(stagedCredential .. ".bak"))
assert(not lfs.attributes(stagedSettings .. ".tmp") and not lfs.attributes(stagedCredential .. ".tmp"))

-- Protect the only valid temporary copy if the filesystem won't allow its
-- repair. A settings edit must not truncate it.
local blocked = newFolder("blocked-staging")
local blockedPath = blocked .. "/settings.json"
write(blockedPath .. ".tmp", JSON.encode(legacy))
local rename = os.rename
os.rename = function(from, to)
    if from == blockedPath .. ".tmp" then return nil, "simulated interrupted repair" end
    return rename(from, to)
end
local opened, recovered = pcall(Store.open, blocked)
os.rename = rename
assert(opened and recovered and recovered.settingsBlocked and recovered.settings.server == server)
assert(not recovered:updateSettings({ target = 2 }))
assert(JSON.decode(read(blockedPath .. ".tmp")).target == 17)
store = assert(Store.open(blocked))
assert(store.settings.target == 17 and not store.settingsBlocked)

-- A failed mirror write must not overwrite the valid primary.
local failure = newFolder("write-failure")
store = assert(Store.open(failure))
assert(store:updateSettings({ server = server, target = 17 }))
assert(lfs.mkdir(failure .. "/settings.json.bak.tmp"))
local previous = read(failure .. "/settings.json")
assert(not store:updateSettings({ target = 5 }))
assert(store.settings.target == 17 and read(failure .. "/settings.json") == previous)
assert(lfs.rmdir(failure .. "/settings.json.bak.tmp"))

-- Existing puzzle progress remains visible even if neither settings copy
-- is recoverable. The surviving credential stays available for origin
-- matching and the user receives a recovery notice, not silent defaults.
local missing = newFolder("settings-lost")
store = assert(Store.open(missing))
assert(store:restore(puzzle, { marks = "#...", completed = false }))
assert(store:saveServerCredential(origin, token))
corrupt(missing .. "/settings.json")
store = assert(Store.open(missing))
assert(store.settings.server == "" and store.records[1].marks == "#...")
assert(store:serverCredential().token == token and store.recoveryNotice:find("Defaults", 1, true))
assert(not store.recoveryNotice:find(token, 1, true))
print("Settings and credential crash-recovery tests passed")
