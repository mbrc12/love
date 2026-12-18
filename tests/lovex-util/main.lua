local function near(a, b, eps)
    return math.abs(a - b) <= (eps or 1e-9)
end

local mathx = lovex.math
local util = lovex.util
local RNG = lovex.random.RNG

-- Scalar math.
assert(near(mathx.clamp(2, 0, 1), 1))
assert(near(mathx.clamp(-2, 0, 1), 0))
assert(near(mathx.clamp(0.5, 1, 0), 0.5))
assert(near(mathx.lerp(10, 20, 0.25), 12.5))
assert(near(mathx.inverseLerp(10, 20, 15), 0.5))
assert(near(mathx.smoothstep(0, 10, 5), 0.5))
assert(near(mathx.remap(5, 0, 10, 0, 100), 50))
assert(mathx.sign(-3) == -1 and mathx.sign(0) == 0 and mathx.sign(3) == 1)
assert(near(mathx.round(1.2345, 2), 1.23))
assert(near(mathx.wrap(-1, 0, 10), 9))
assert(near(mathx.pingpong(11, 10), 9))
assert(near(mathx.approach(0, 10, 3), 3))
assert(mathx.approximately(1.0000001, 1))
assert(near(mathx.distance(0, 0, 3, 4), 5))
assert(near(mathx.normalizeAngle(3 * math.pi), -math.pi))
assert(near(mathx.angleDelta(0, math.pi / 2), math.pi / 2))
assert(near(mathx.lerpAngle(0, math.pi, 0.5), -math.pi / 2))

-- Vector additions.
local v = mathx.Vec2.fromAngle(0, 2)
assert(near(v.x, 2) and near(v.y, 0))
assert(near(v:angle(), 0))
local p = mathx.Vec2(1, 2):perp()
assert(near(p.x, -2) and near(p.y, 1))
local r = mathx.Vec2(1, 0):rotated(math.pi / 2)
assert(near(r.x, 0) and near(r.y, 1))
local rotating = mathx.Vec2(1, 0)
rotating:rotate(math.pi / 2)
assert(near(rotating.x, 0) and near(rotating.y, 1))
assert(near(mathx.Vec2(1, 0):angleTo(mathx.Vec2(0, 1)), math.pi / 2))
local clamped = mathx.Vec2(10, 0):clampLength(4)
assert(near(clamped:length(), 4))
local projected = mathx.Vec2(3, 4):project(mathx.Vec2(1, 0))
assert(near(projected.x, 3) and near(projected.y, 0))
local reflected = mathx.Vec2(1, -1):reflect(mathx.Vec2(0, 1))
assert(near(reflected.x, 1) and near(reflected.y, 1))
assert(near(mathx.Vec3(0, 0, 10):clampLength(3):length(), 3))

-- Table and string utilities. All arrays are 1-based.
local source = { a = 1, b = 2 }
local copy = util.copy(source)
assert(copy.a == 1 and copy.b == 2 and copy ~= source)
assert(util.merge(copy, { b = 3, c = 4 }) == copy and copy.b == 3 and copy.c == 4)
assert(util.defaults(copy, { a = 9, d = 5 }) == copy and copy.a == 1 and copy.d == 5)
assert(util.size(source) == 2)
local keyCount = 0
for _, _ in ipairs(util.keys(source)) do keyCount = keyCount + 1 end
local valueCount = 0
for _, _ in ipairs(util.values(source)) do valueCount = valueCount + 1 end
assert(keyCount == 2 and valueCount == 2)

local array = { "a", "b", "c" }
assert(util.contains(array, "b"))
assert(util.index_of(array, "c") == 3)
assert(util.remove_value(array, "b"))
assert(#array == 2 and array[1] == "a" and array[2] == "c")
assert(util.append_all(array, { "d", "e" }))
assert(#array == 4 and array[3] == "d" and array[4] == "e")
assert(util.split("a..b", ".")[1] == "a")
assert(util.split("a..b", ".")[2] == "")
assert(util.split("a..b", ".")[3] == "b")
assert(util.join({ "a", 2, true }, ",") == "a,2,true")
assert(util.trim("  hi \n") == "hi")
assert(util.starts_with("hello", "he"))
assert(util.ends_with("hello", "lo"))
assert(not pcall(util.split, "a", ""))

-- Screen placement helpers.
local fit = util.fit(256, 224, 960, 540, { integer = true })
assert(fit.scale == 2 and fit.x == 224 and fit.y == 46)
assert(fit.width == 512 and fit.height == 448)
local canvasPoint = util.screenToCanvas(fit.x + 10, fit.y + 20, fit)
assert(near(canvasPoint.x, 5) and near(canvasPoint.y, 10))
local screenPoint = util.canvasToScreen(5, 10, fit)
assert(near(screenPoint.x, fit.x + 10) and near(screenPoint.y, fit.y + 20))
local fitTransform = util.screenToCanvasTransform(fit)
local tx, ty = fitTransform:transformPoint(fit.x + 10, fit.y + 20)
assert(near(tx, 5) and near(ty, 10))
local freeFit = util.fit(256, 224, 960, 540)
assert(near(freeFit.scale, 540 / 224))
assert(not pcall(util.fit, 0, 224, 960, 540))
assert(not pcall(util.screenToCanvasTransform, { x = 0, y = 0, scale = 0 }))

-- Color helpers.
local c = util.hexToColor("#fff")
assert(c[1] == 1 and c[2] == 1 and c[3] == 1 and c[4] == 1)
c = util.hexToColor("ff000080")
assert(c[1] == 1 and c[2] == 0 and c[3] == 0 and near(c[4], 128 / 255))
c = util.hexToColor("#0f08")
assert(c[1] == 0 and c[2] == 1 and c[3] == 0 and near(c[4], 136 / 255))
assert(util.colorToHex({ 1, 0, 0 }) == "#ff0000")
assert(util.colorToHex({ 0, 1, 0, 0.5 }) == "#00ff0080")
assert(util.colorToHex({ 2, -1, 0, 1 }) == "#ff0000")
assert(util.colorToHex({ 1, 1, 1, 1 }) == "#ffffff")
assert(util.colorToHex(util.hexToColor("#12ab34cd")) == "#12ab34cd")
assert(not pcall(util.hexToColor, "#12"))
assert(not pcall(util.hexToColor, "#gggggg"))
assert(not pcall(util.hexToColor, 123))
assert(not pcall(util.colorToHex, "red"))
assert(util.srgbToLinear(0) == 0 and util.srgbToLinear(1) == 1)
assert(near(util.srgbToLinear(0.5), 0.21404114048223255, 1e-12))
assert(near(util.linearToSrgb(0.21404114048223255), 0.5, 1e-12))
assert(near(util.linearToSrgb(util.srgbToLinear(0.25)), 0.25, 1e-12))
assert(util.linearToSrgb(0) == 0 and near(util.linearToSrgb(1), 1, 1e-12))
local linear = util.srgbToLinear({ 0.5, 0.25, 1, 0.3 })
assert(near(linear[1], 0.21404114048223255, 1e-12) and near(linear[2], util.srgbToLinear(0.25), 1e-12))
assert(linear[3] == 1 and linear[4] == 0.3)
local gamma = util.linearToSrgb(linear)
assert(near(gamma[1], 0.5, 1e-12) and near(gamma[2], 0.25, 1e-12) and gamma[4] == 0.3)
assert(not pcall(util.srgbToLinear, math.huge))
assert(not pcall(util.linearToSrgb, { 1, 2 }))

-- Deterministic RNG golden values. These come from an independent reference
-- implementation using the same seed expansion.
local seed = 0x123456789abcdef0
assert(near(RNG("default", seed):random(), 0.8754491619232281, 1e-15))
assert(near(RNG("fast", seed):random(), 0.7708731096390931, 1e-15))
assert(near(RNG("secure", seed):random(), 0.14960689145047523, 1e-15))

local a = RNG("default", 42)
local b = RNG("default", 42)
for i = 1, 100 do assert(a:random() == b:random()) end
local c = RNG("default", 43)
assert(c:random() ~= RNG("default", 42):random())

local rng = RNG("default", 99)
for _ = 1, 1000 do
    local value = rng:integer(-3, 5)
    assert(value >= -3 and value <= 5)
    local f = rng:random()
    assert(f >= 0 and f < 1)
end
assert(rng:integer(1, 1) == 1)
assert(rng:bool(0) == false and rng:bool(1) == true)
assert(rng:sign() == 1 or rng:sign() == -1)
assert(near(rng:direction():length(), 1))

local deck = { "a", "b", "c", "d", "e" }
local original = util.copy(deck)
local shuffled = RNG("default", 7):shuffled(deck)
assert(#shuffled == 5)
assert(deck[1] == original[1] and deck[5] == original[5], "shuffled must not mutate its input")
local seen = {}
for _, value in ipairs(shuffled) do seen[value] = true end
for _, value in ipairs(original) do assert(seen[value]) end
local again = RNG("default", 7):shuffled(deck)
for i = 1, #deck do assert(shuffled[i] == again[i]) end
RNG("default", 7):shuffle(deck)
for i = 1, #deck do assert(deck[i] == again[i]) end

local picked, index = RNG("default", 5):choice({ "a", "b", "c" })
assert(picked == "a" or picked == "b" or picked == "c")
assert(index >= 1 and index <= 3)
local weighted, weightedIndex = RNG("default", 5):choice({ "never", "always", "never2" }, { 0, 1, 0 })
assert(weighted == "always" and weightedIndex == 2)
assert(RNG("default", 5):choice({}) == nil)
assert(not pcall(function() RNG("default", 5):choice({ "a" }, { 1, 2 }) end))
assert(not pcall(function() RNG("default", 5):choice({ "a", "b" }, { 0, 0 }) end))
assert(not pcall(function() RNG("default", 5):choice({ "a" }, { -1 }) end))

assert(RNG("fast", 1):flavor() == "fast")
assert(RNG("default", 1):flavor() == "default")
assert(RNG("secure", 1):flavor() == "secure")


-- StateMachine: one active state, bounded history, lifecycle order.
local SM = lovex.util.StateMachine
assert(type(SM) == "table" and type(SM.new) == "function")

local smlog = {}
local function makeMachineDef()
    local states = {
        idle = {
            enter = function(self, machine, tag)
                self.tag = tag
                smlog[#smlog + 1] = "idle.enter:" .. tostring(tag)
            end,
            update = function(self, machine, dt, extra)
                self.last = dt
                self.extra = extra
                smlog[#smlog + 1] = "idle.update:" .. tostring(dt) .. ":" .. tostring(extra)
            end,
            exit = function(self, machine)
                smlog[#smlog + 1] = "idle.exit"
            end,
        },
        walk = {
            enter = function(self, machine, tag)
                self.tag = tag
                self.previous = machine:getRecent(0)
                smlog[#smlog + 1] = "walk.enter:" .. tostring(tag) .. ":" .. tostring(self.previous)
            end,
            update = function(self, machine, dt)
                smlog[#smlog + 1] = "walk.update:" .. tostring(dt)
            end,
            exit = function(self, machine)
                smlog[#smlog + 1] = "walk.exit"
            end,
        },
        run = {
            enter = function(self, machine)
                self.history = machine:getHistory()
                smlog[#smlog + 1] = "run.enter:" .. tostring(self.history[1])
            end,
            exit = function(self, machine)
                smlog[#smlog + 1] = "run.exit"
            end,
        },
    }
    return { initial = "idle", historySize = 3, states = states }
end

local machine = SM.new(makeMachineDef(), "start")
assert(machine:getCurrent() == "idle")
assert(machine:getRecent(0) == nil)
local emptyHistory = machine:getHistory()
assert(#emptyHistory == 0)
assert(smlog[1] == "idle.enter:start")

smlog = {}
machine:update(0.25, "extra")
assert(machine:getCurrent() == "idle")
assert(smlog[1] == "idle.update:0.25:extra")

smlog = {}
assert(machine:switch("walk", "tag2") == machine)
assert(machine:getCurrent() == "walk")
assert(table.concat(smlog, ",") == "idle.exit,walk.enter:tag2:idle")
local history = machine:getHistory()
assert(#history == 1 and history[1] == "idle")
assert(machine:getRecent() == "idle" and machine:getRecent(0) == "idle")
assert(machine:getRecent(1) == nil)

-- History is newest first, bounded, and returned as a copy.
smlog = {}
machine:switch("run")
machine:switch("idle", "again")
machine:switch("walk", "third")
machine:switch("run")
history = machine:getHistory()
assert(#history == 3)
assert(history[1] == "walk" and history[2] == "idle" and history[3] == "run")
history[1] = "mutated"
assert(machine:getRecent(0) == "walk")
assert(machine:getRecent(1) == "idle")
assert(machine:getRecent(2) == "run")
assert(machine:getRecent(3) == nil)

-- Switching to the current state re-enters it and records the old name.
smlog = {}
machine:switch("run")
assert(machine:getCurrent() == "run")
assert(smlog[1] == "run.exit" and smlog[2] == "run.enter:run")
assert(machine:getRecent(0) == "run")

-- Invalid definitions and calls.
assert(not pcall(function() SM.new({ initial = "idle", states = {} }) end))
assert(not pcall(function() SM.new({ initial = "missing", states = { idle = {} } }) end))
assert(not pcall(function() SM.new({ initial = "idle", states = { idle = 5 } }) end))
assert(not pcall(function() SM.new({ initial = "idle", states = { idle = { update = 1 } } }) end))
assert(not pcall(function() SM.new({ initial = "idle", historySize = 0, states = { idle = {} } }) end))
assert(not pcall(function() SM.new({ initial = "idle", historySize = 1.5, states = { idle = {} } }) end))
assert(not pcall(function() machine:switch("nope") end))
assert(not pcall(function() machine:switch(5) end))
assert(not pcall(function() machine:getRecent(-1) end))
assert(not pcall(function() machine:getRecent(1.5) end))
assert(not pcall(function() machine:update(0 / 0) end))
assert(not pcall(function() machine:update(math.huge) end))

-- A failing exit leaves the machine on its current state and history unchanged.
local failLog = {}
local failingMachine = SM.new({
    initial = "a",
    historySize = 2,
    states = {
        a = { exit = function() error("exit boom") end },
        b = { enter = function() failLog[#failLog + 1] = "b.enter" end },
    },
})
local beforeHistory = failingMachine:getHistory()
local ok, err = pcall(function() failingMachine:switch("b") end)
assert(not ok and tostring(err):find("exit boom", 1, true))
assert(failingMachine:getCurrent() == "a")
assert(#failingMachine:getHistory() == #beforeHistory and #failLog == 0)

-- Switching from enter is rejected; the machine is not constructed if initial enter fails.
local okEnter, errEnter = pcall(function()
    return SM.new({
        initial = "a",
        states = {
            a = { enter = function(self, m) m:switch("b") end },
            b = {},
        },
    })
end)
assert(not okEnter and tostring(errEnter):find("cannot switch", 1, true))

-- Switching from exit is rejected too, but the outer switch completes and the busy guard is released.
local exitAttempt = SM.new({
    initial = "a",
    states = {
        a = {
            exit = function(self, m)
                local ok, err = pcall(function() m:switch("b") end)
                assert(not ok and tostring(err):find("cannot switch", 1, true))
            end,
        },
        b = {},
    },
})
assert(exitAttempt:switch("b"))
assert(exitAttempt:getCurrent() == "b")

-- A failing enter leaves the target state selected and history updated, and the guard is released.
local enterFail = SM.new({
    initial = "a",
    states = {
        a = {},
        b = { enter = function() error("enter boom") end },
    },
})
local okE, errE = pcall(function() enterFail:switch("b") end)
assert(not okE and tostring(errE):find("enter boom", 1, true))
assert(enterFail:getCurrent() == "b")
assert(enterFail:getRecent(0) == "a")
assert(enterFail:switch("a"))

-- Switching from update takes effect immediately and is allowed.
local updateSwitchLog = {}
local updateSwitch = SM.new({
    initial = "a",
    states = {
        a = { update = function(self, m) m:switch("b") end },
        b = { enter = function() updateSwitchLog[#updateSwitchLog + 1] = "b.enter" end },
    },
})
updateSwitch:update(0.1)
assert(updateSwitch:getCurrent() == "b")
assert(table.concat(updateSwitchLog, ",") == "b.enter")

print("LOVEX_UTIL_TEST_OK")
love.event.quit()
