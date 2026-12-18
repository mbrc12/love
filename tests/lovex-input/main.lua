-- lovex.input smoke test. Uses injected events so it needs no real devices.

local input = lovex.input
assert(type(input) == "table")
assert(type(input.update) == "function")

local function near(a, b, eps)
    return math.abs(a - b) <= (eps or 1e-6)
end

-- Basic button edges and buffered claims.
input.bind("jump", "button", {
    "scan:space",
    "pad:a",
}, { buffer = 0.12 })

input.inject({ type = "keydown", scan = "space" })
input.update(0.016)
assert(input.held("jump"), "jump should be held")
assert(input.pressed("jump"), "jump should be pressed")
assert(input.released("jump") == false)
assert(input.value("jump") == 1, "button value should be 1")
assert(input.buffered("jump"), "press should be buffered")
assert(input.claim("jump"), "first claim should succeed")
assert(input.claim("jump") == false, "claim should consume the press")

input.inject({ type = "keyup", scan = "space" })
input.update(0.016)
assert(input.released("jump"), "jump should be released")
assert(input.held("jump") == false)

input.update(0.016)
assert(input.pressed("jump") == false, "edge should last one tick")
assert(input.released("jump") == false, "edge should last one tick")

-- Press and release between updates: both edges must survive.
input.bind("quick", "button", { "scan:space" })
input.inject({ type = "keydown", scan = "space" })
input.inject({ type = "keyup", scan = "space" })
input.update(0.016)
assert(input.pressed("quick"), "same-tick press should be reported")
assert(input.released("quick"), "same-tick release should be reported")
assert(input.held("quick") == false)

-- Vector composite, digital normalisation and stick input.
input.bind("move", "vector2", {
    { keys = { up = "scan:w", down = "scan:s", left = "scan:a", right = "scan:d" } },
    "stick:left",
    "dpad",
}, { deadzone = 0.25 })

input.inject({ type = "keydown", scan = "w" })
input.inject({ type = "keydown", scan = "d" })
input.update(0.016)
local move = input.value("move")
assert(near(move.x, 1 / math.sqrt(2)) and near(move.y, -1 / math.sqrt(2)), "diagonal should be normalised")
assert(input.held("move"), "vector should be held")
assert(input.pressed("move"), "vector should have an edge")
input.inject({ type = "keyup", scan = "w" })
input.inject({ type = "keyup", scan = "d" })
input.update(0.016)
assert(input.released("move"), "vector should release")

-- Axis bindings, deadzone and trigger threshold.
input.bind("aim", "axis", { "pad:leftx", "pad:triggerright" }, { deadzone = 0.2, threshold = 0.5 })
input.inject({ type = "gamepadaxis", axis = "triggerright", value = 0.75 })
input.update(0.016)
assert(near(input.value("aim"), (0.75 - 0.2) / 0.8), "trigger value should be deadzone-rescaled")
assert(input.held("aim"), "trigger should cross threshold")
input.inject({ type = "gamepadaxis", axis = "triggerright", value = 0.0 })
input.update(0.016)
assert(input.released("aim"), "trigger should release")

-- Directional stick bindings.
input.bind("stickUp", "button", { "stick:left:up" }, { threshold = 0.5 })
input.inject({ type = "gamepadaxis", axis = "lefty", value = -0.75 })
input.update(0.016)
assert(input.pressed("stickUp") and input.held("stickUp"), "left stick up should press a button")
assert(near(input.value("stickUp"), 0.75), "stick direction should keep its strength")
input.inject({ type = "gamepadaxis", axis = "lefty", value = 0.0 })
input.update(0.016)
assert(input.released("stickUp"), "left stick up should release")

-- Context priority and exclusivity.
input.bind("pause", "button", { "scan:p" })
local menu = input.context("menu", { priority = 50, exclusive = true })
menu:bind("accept", "button", { "scan:return" }, { buffer = 0.2 })
input.push(menu)
input.inject({ type = "keydown", scan = "p" })
input.inject({ type = "keydown", scan = "return" })
input.update(0.016)
assert(input.held("pause") == false, "exclusive context must hide the default context")
assert(input.pressed("accept"), "exclusive context should receive input")
assert(input.claim("accept"), "menu press should be claimable")
input.inject({ type = "keyup", scan = "p" })
input.inject({ type = "keyup", scan = "return" })
input.update(0.016)
assert(input.released("accept"), "menu accept should release")
input.pop()
input.update(0.016)
assert(input.held("pause") == false, "held key must not leak into a reactivated context")
assert(input.pressed("pause") == false, "reactivation must not create a press edge")

-- Hold interaction and progress.
input.bind("charge", "button", { "scan:c" }, { hold = 0.1 })
input.inject({ type = "keydown", scan = "c" })
input.update(0.04)
local phase = input.status("charge").phase
assert(phase == "started" or phase == "ongoing", "hold should start")
input.update(0.1)
assert(input.status("charge").phase == "performed", "hold should perform")
assert(input.status("charge").progress == 1)
input.inject({ type = "keyup", scan = "c" })
input.update(0.016)
assert(input.released("charge"), "hold action should release")

-- Tap interaction.
input.bind("tap", "button", { "scan:t" }, { tap = 0.1 })
input.inject({ type = "keydown", scan = "t" })
input.update(0.03)
input.inject({ type = "keyup", scan = "t" })
input.update(0.01)
assert(input.status("tap").phase == "performed", "tap should perform")

-- Multi-tap interaction.
input.bind("double", "button", { "scan:g" }, { multiTap = { count = 2, window = 0.2 } })
input.inject({ type = "keydown", scan = "g" })
input.inject({ type = "keyup", scan = "g" })
input.update(0.016)
assert(input.status("double").phase == "ongoing", "first tap should be ongoing")
input.inject({ type = "keydown", scan = "g" })
input.inject({ type = "keyup", scan = "g" })
input.update(0.016)
assert(input.status("double").phase == "performed", "second tap should perform")

-- Repeat.
input.bind("repeatAction", "button", { "scan:r" }, { ["repeat"] = { delay = 0.05, rate = 0.05 } })
input.inject({ type = "keydown", scan = "r" })
input.update(0.06)
input.update(0.06)
assert(input.status("repeatAction")["repeat"] >= 1, "repeat should fire after its delay")
input.update(0.05)
assert(input.status("repeatAction")["repeat"] >= 1, "repeat should keep firing")
input.inject({ type = "keyup", scan = "r" })
input.update(0.016)

-- Pointer position, delta and transform round-trip.
local transform = love.math.newTransform(10, 20)
input.setPointerTransform(transform)
local got = input.getPointerTransform()
assert(got and got:getMatrix() ~= nil)
input.inject({ type = "mousemove", x = 5, y = 6 })
input.update(0.016)
local ptr = input.pointer()
assert(ptr.x == 15 and ptr.y == 26, "pointer should use the configured transform")
input.inject({ type = "mousedown", button = "left", x = 5, y = 6 })
input.update(0.016)
ptr = input.pointer()
assert(ptr.down and ptr.pressed, "pointer button should press")
input.inject({ type = "mouseup", button = "left", x = 5, y = 6 })
input.update(0.016)
ptr = input.pointer()
assert(ptr.down == false and ptr.released, "pointer button should release")
input.setPointerTransform(nil)
assert(input.getPointerTransform() == nil, "clearing the transform should clear the getter")

-- Modifier chords suppress plain siblings in the same context.
input.bind("plainS", "button", { "scan:s" })
input.bind("save", "button", { "scan:s" }, { mods = { "ctrl" }, buffer = 0.1 })
input.inject({ type = "keydown", scan = "s" })
input.update(0.016)
assert(input.pressed("plainS"), "plain key should fire without the modifier")
input.inject({ type = "keyup", scan = "s" })
input.update(0.016)
input.inject({ type = "keydown", scan = "lctrl" })
input.inject({ type = "keydown", scan = "s" })
input.update(0.016)
assert(input.pressed("save"), "modified binding should fire")
assert(input.pressed("plainS") == false, "plain sibling should be suppressed by the chord")
input.inject({ type = "keyup", scan = "s" })
input.inject({ type = "keyup", scan = "lctrl" })
input.update(0.016)

input.bind("guard", "button", { "scan:h" })
input.bind("chorded", "button", { "scan:j" }, { chord = "guard" })
input.inject({ type = "keydown", scan = "j" })
input.update(0.016)
assert(input.pressed("chorded") == false, "chord should require its partner")
input.inject({ type = "keydown", scan = "h" })
input.update(0.016)
assert(input.held("chorded"), "chord should activate when its partner is down")
input.inject({ type = "keyup", scan = "j" })
input.inject({ type = "keyup", scan = "h" })
input.update(0.016)

-- Focus loss releases held controls.
input.inject({ type = "keydown", scan = "space" })
input.update(0.016)
assert(input.held("jump"))
input.inject({ type = "focuslost" })
input.update(0.016)
assert(input.held("jump") == false, "focus loss should release keys")
assert(input.released("jump"), "focus loss should emit release")

-- Buffer expiry.
input.bind("buffered", "button", { "scan:b" }, { buffer = 0.05 })
input.inject({ type = "keydown", scan = "b" })
input.inject({ type = "keyup", scan = "b" })
input.update(0.016)
assert(input.buffered("buffered"))
input.update(0.06)
assert(input.buffered("buffered") == false, "old buffered press should expire")

-- Invalid hysteresis is rejected.
local okHysteresis = pcall(function()
    input.bind("badHysteresis", "button", { "scan:x" }, { threshold = 0.4, releaseThreshold = 0.5 })
end)
assert(not okHysteresis, "releaseThreshold above threshold should be rejected")

print("LOVEX_INPUT_TEST_OK")
love.event.quit()
