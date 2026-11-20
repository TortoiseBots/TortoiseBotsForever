-- Mock test of the ForeverLua toolkit (plain `lua5.4`, no server): fake World/Map/handles, the real tt_*.lua files.
-- Run: lua5.4 forever/lua/tests/mock_tt_test.lua   (from the repository root)
package.path = "forever/lua/tt/?.lua;" .. package.path

local fails, count = 0, 0
local function check(name, cond, detail)
    count = count + 1
    if not cond then
        fails = fails + 1
        print("FAIL " .. name .. (detail and (": " .. tostring(detail)) or ""))
    end
end

-- ---- engine API stand-ins -----------------------------------------------------------------------------------------
local function encode(v)
    local t = type(v)
    if v == nil or v == Json_null then return "null" end
    if t == "boolean" or t == "number" then return tostring(v) end
    if t == "string" then return '"' .. v:gsub('"', '\\"') .. '"' end
    if t == "table" then
        local n = 0
        for _ in pairs(v) do n = n + 1 end
        if n == #v then
            local p = {}
            for i = 1, n do p[i] = encode(v[i]) end
            return "[" .. table.concat(p, ",") .. "]"
        end
        local keys = {}
        for k in pairs(v) do keys[#keys + 1] = k end
        table.sort(keys)
        local p = {}
        for _, k in ipairs(keys) do p[#p + 1] = '"' .. k .. '":' .. encode(v[k]) end
        return "{" .. table.concat(p, ",") .. "}"
    end
    return '"?"'
end
Json_null = {}
Json = { null = Json_null, encode = encode }

local handlers, timers, now = {}, {}, 1000
Cmd = { register = function(root, fn, sec) handlers[root] = fn end }
Timer = { after = function(ms, fn) timers[#timers + 1] = { due = now + ms, fn = fn } end }
local function advance(ms)
    now = now + ms
    local keep = {}
    for _, t in ipairs(timers) do
        if t.due <= now then t.fn() else keep[#keep + 1] = t end
    end
    timers = keep
end

-- handles: a table with the methods the toolkit calls
local objects, byGuid = {}, {}
local function mk(kind, guid, t)
    local o = { _k = kind, _g = guid, x = t.x or 0, y = t.y or 0, z = t.z or 0, entry = t.entry or 0, name = t.name or "x",
        hp = t.hp or 100, maxhp = t.maxhp or 100, alive = t.alive ~= false, combat = t.combat or false,
        hostile = t.hostile ~= false, rank = t.rank or 0, owner = t.owner, sec = t.sec or 0, mapId = 0, group = nil,
        gone = false, boss = t.boss or false, teleported = nil }
    local H = {}
    function H:valid() return not o.gone end
    function H:guid() return o._g end
    function H:kind() return o._k end
    function H:pos() if o.gone then return nil end return o.x, o.y, o.z, 0 end
    function H:entry() return o.entry end
    function H:name() return o.name end
    function H:alive() return o.alive end
    function H:health() return o.hp end
    function H:maxHealth() return o.maxhp end
    function H:healthPct() return o.hp * 100 / o.maxhp end
    function H:inCombat() return o.combat end
    function H:victim() return nil end
    function H:casting() return nil end
    function H:channel() return nil end
    function H:aura() return nil end
    function H:isHostileTo() return o.hostile end
    function H:spawnId() return 77 end
    function H:rank() return o.rank end
    function H:home() return o.x, o.y, o.z, 0 end
    function H:isBoss() return o.boss end
    function H:owner() return o.owner end
    function H:despawn() o.gone = true return true end
    function H:kill() o.alive = false return true end
    function H:mapId() return 0 end
    function H:instanceId() return 0 end
    function H:security() return o.sec end
    function H:group() return o.group end
    function H:message(text) o.inbox = o.inbox or {}; o.inbox[#o.inbox + 1] = text end
    function H:teleport(m, x, y, z, ang) o.x, o.y, o.z = x, y, z; o.teleported = true return true end
    function H:run(line) return true, { "ok: " .. line } end
    function H:map() return objects.map end
    H._o = o
    objects[guid] = H
    byGuid[guid] = H
    return H
end

local map = {}
function map:id() return 0 end
function map:instance() return 0 end
function map:isDungeon() return false end
function map:valid() return true end
function map:height(x, y, z) return 10.0 end
function map:los(...) return true end
function map:find(g) return byGuid[g] end
function map:creatures(x, y, z, r, q)
    local out = {}
    for _, h in pairs(byGuid) do
        local o = h._o
        if o._k == "creature" and not o.gone and ((q.alive and o.alive) or (q.dead and not o.alive)) then
            local dx, dy, dz = o.x - x, o.y - y, o.z - z
            if math.sqrt(dx * dx + dy * dy + dz * dz) <= r and (not q.entry or q.entry == o.entry) then out[#out + 1] = h end
        end
    end
    table.sort(out, function(a, b) return a:guid() < b:guid() end)
    return out
end
function map:gameObjects() return {} end
objects.map = map

World = { now = function() return 1234 end, clock = function() return now end,
    player = function(g) local h = byGuid[g]; return h and h._o._k == "player" and h or nil end }

-- ---- the world --------------------------------------------------------------------------------------------------
local gm = mk("player", "P-gm", { x = 0, y = 0, z = 10, sec = 3, name = "Gm" })
local bot1 = mk("player", "P-b1", { x = 1, y = 0, z = 10, name = "Bot1" })
local bot2 = mk("player", "P-b2", { x = -1, y = 0, z = 10, name = "Bot2" })
local list = { bot1, bot2 }
bot1._o.group, bot2._o.group, gm._o.group = list, list, list
mk("creature", "C-1", { x = 10, y = 0, z = 10, entry = 100, name = "Hostile Near" })
mk("creature", "C-2", { x = 30, y = 0, z = 10, entry = 101, name = "Hostile Far", hostile = true })
mk("creature", "C-3", { x = 12, y = 0, z = 10, entry = 102, name = "Friendly", hostile = false })
mk("creature", "C-4", { x = 14, y = 0, z = 40, entry = 103, name = "Above", hostile = true })
mk("creature", "C-5", { x = 15, y = 0, z = 10, entry = 104, name = "Boss", hostile = true, rank = 3, boss = true })
mk("creature", "C-6", { x = 16, y = 0, z = 10, entry = 105, name = "Skipme", hostile = true })

require("tt_core")
require("tt_query")
require("tt_actions")

local function run(args, player, security)
    local replies = {}
    local ctx = { player = player, security = security or 3, args = args, id = "tx1", tail = table.concat(args, " ") }
    function ctx:reply(text) replies[#replies + 1] = text end
    handlers.tt(ctx)
    return replies
end

local function decode(line)
    -- tiny check helpers instead of a decoder: find fragments
    return line
end

-- ---- tests ------------------------------------------------------------------------------------------------------
local r = run({ "help" }, gm)
check("help answers", #r == 1 and r[1]:find('"cmd":"help"') and r[1]:find('"id":"tx1"'), r[1])

r = run({ "q", "units", "40" }, gm, 2)
check("below min rank: not_allowed", r[1] and r[1]:find('"err":"not_allowed"'), r[1])

r = run({ "q", "units", "40" }, gm)
check("q units ok", r[1] and r[1]:find('"ok":true') and r[1]:find('"cmd":"q.units"'), r[1])
check("q units: hostile near listed", r[1]:find('"Hostile Near"', 1, true))
check("q units: far one is outside r=40? it is at 30 so inside", r[1]:find('"Hostile Far"', 1, true))
check("q units: friendly filtered out", not r[1]:find('"Friendly"', 1, true))
check("q units: z far unit listed (2D radius)", r[1]:find('"Above"', 1, true))
check("q units: guid is the opaque string", r[1]:find('"g":"C-1"', 1, true))

r = run({ "q", "units", "40", "all" }, gm)
check("q units all: friendly listed", r[1]:find('"Friendly"', 1, true))

r = run({ "q", "unit", "C-1" }, gm)
check("q unit: asked guid echoed", r[1]:find('"asked":"C-1"', 1, true) and r[1]:find('"ok":true'), r[1])
r = run({ "q", "unit", "C-404" }, gm)
check("q unit: unknown guid", r[1]:find('"err":"not_found"', 1, true), r[1])

r = run({ "q", "los", "0", "0", "10", "C-1", "C-404" }, gm)
check("q los: found and not_found entries", r[1]:find('"in":true', 1, true) and r[1]:find('"err":"not_found"', 1, true), r[1])
r = run({ "q", "los", "0", "0", "10" }, gm)
check("q los: usage", r[1]:find('"err":"usage"', 1, true), r[1])

r = run({ "q", "floor" }, gm)
check("q floor ok", r[1]:find('"floor":10', 1, true), r[1])

r = run({ "q", "group" }, gm)
check("q group: members listed", r[1]:find('"Bot1"', 1, true) and r[1]:find('"Bot2"', 1, true), r[1])

-- quiet: two reads
r = run({ "quiet", "20", "w=5", "skip=105" }, gm)
check("quiet read 1", #r == 1 and r[1]:find('"read":1', 1, true) and r[1]:find('"final":false', 1, true), r[1])
check("quiet read 1: hostile within 20 seen", r[1]:find('"quiet_now":false', 1, true), r[1])
advance(5000)
check("quiet read 2 arrives to the caller", gm._o.inbox and #gm._o.inbox == 1 and gm._o.inbox[1]:find('"read":2', 1, true) and gm._o.inbox[1]:find('"final":true', 1, true), gm._o.inbox and gm._o.inbox[1])

-- quiet when nothing hostile is near
objects["C-1"]._o.gone = true
objects["C-5"]._o.gone = true
objects["C-6"]._o.gone = true
r = run({ "quiet", "20", "w=0" }, gm)
check("quiet w=0 final and quiet", r[1]:find('"final":true', 1, true) and r[1]:find('"quiet":true', 1, true), r[1])

-- clearto: friendly protected, boss skipped, skip= honoured, dz window
objects["C-1"]._o.gone, objects["C-5"]._o.gone, objects["C-6"]._o.gone = false, false, false
r = run({ "clearto", "0", "12", "0", "10", "20", "skip=105" }, gm)
check("clearto ok", r[1]:find('"ok":true', 1, true), r[1])
check("clearto removed the hostile", objects["C-1"]._o.gone == true)
check("clearto left the friendly", objects["C-3"]._o.gone == false)
check("clearto left the boss", objects["C-5"]._o.gone == false and r[1]:find('"why":"boss"', 1, true), r[1])
check("clearto left the skip entry", objects["C-6"]._o.gone == false and r[1]:find('"why":"skip"', 1, true), r[1])
r = run({ "clearto", "0", "12", "0", "10", "20", "all=1" }, gm)
check("clearto all=1 removes the friendly", objects["C-3"]._o.gone == true, r[1])

-- no reference member: refuse
bot1._o.sec, bot2._o.sec = 3, 3
r = run({ "clearto", "0", "12", "0", "10", "20" }, gm)
check("clearto without a non-GM reference refuses", r[1]:find('"err":"no_reference"', 1, true), r[1])
bot1._o.sec, bot2._o.sec = 0, 0

-- place
r = run({ "place", "here" }, gm)
check("place read 1", r[1]:find('"read":1', 1, true) and r[1]:find('"Bot1"', 1, true), r[1])
check("place moved both bots", bot1._o.teleported and bot2._o.teleported)
advance(4000)
check("place read 2 final", gm._o.inbox and gm._o.inbox[#gm._o.inbox]:find('"read":2', 1, true) and gm._o.inbox[#gm._o.inbox]:find('"placed":true', 1, true), gm._o.inbox and gm._o.inbox[#gm._o.inbox])
bot1._o.combat = true
r = run({ "place", "here" }, gm)
check("place refuses a fighting member", r[1]:find('"err":"in_combat"', 1, true), r[1])
r = run({ "place", "here", "force" }, gm)
check("place force", r[1]:find('"read":1', 1, true), r[1])

-- reset
r = run({ "reset", "533" }, gm)
check("reset runs the unbind", r[1]:find('"handled":true', 1, true), r[1])
r = run({ "bogus" }, gm)
check("unknown sub: usage", r[1]:find('"err":"usage"', 1, true), r[1])

-- reply line cap: a long list is cut and flagged
for i = 1, 60 do mk("creature", "L-" .. i, { x = 5 + i * 0.1, y = 0, z = 10, entry = 500 + i, name = string.rep("n", 80) }) end
r = run({ "q", "units", "40", "all" }, gm)
check("long list is cut to the line cap and flagged", #r[1] <= 3600 + 20 and r[1]:find('"trunc":true', 1, true), #r[1])

print(string.format("%d checks, %d failed", count, fails))
os.exit(fails == 0 and 0 or 1)
