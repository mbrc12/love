local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error")
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

local function contains(list, needle)
    for _, value in ipairs(list) do
        if tostring(value):find(needle, 1, true) then
            return true
        end
    end
    return false
end

local function joinContains(list, needle)
    return contains(list, needle)
end

function love.load()
    local dbg = lovex.debug
    assert(type(dbg) == "table")
    assert(type(dbg.pretty) == "function")
    assert(type(dbg.provide) == "function")
    assert(type(dbg.startServer) == "function")
    assert(type(dbg.REPL) == "table")
    assert(type(dbg.UI) == "table")

    -- Pretty printing.
    assert(dbg.pretty({ 1, 2, 3 }) == "{1, 2, 3}")
    local object = dbg.pretty({ a = 1, b = "x" })
    assert(object:find('"a" = 1', 1, true) and object:find('"b" = "x"', 1, true))
    local cycle = {}
    cycle.self = cycle
    assert(dbg.pretty(cycle):find("<cycle>", 1, true))
    local deep = { a = { b = { c = { d = 1 } } } }
    assert(dbg.pretty(deep, { depth = 1 }):find("...", 1, true))
    assert(dbg.pretty({ 1, 2, 3, 4 }, { maxItems = 2 }):find("...", 1, true))
    assert(dbg.pretty("abcdef", { maxString = 3 }):find("...", 1, true))
    assert(dbg.pretty(1 / 0) == "inf")
    assert(dbg.pretty(0 / 0) == "nan")
    expectError(function() dbg.pretty(1, 5) end, "options must be a table")
    expectError(function() dbg.pretty(1, { extra = 1 }) end, "unknown pretty options field")
    expectError(function() dbg.pretty(1, { depth = -1 }) end, "depth")

    -- Logging, levels, sinks, assertions and call wrapper.
    local lines = {}
    dbg.setSink(function(line) table.insert(lines, line) end)
    assert(dbg.getLevel() == "trace")
    dbg.trace("trace", 1)
    dbg.info("hello", 42, { a = 1 })
    dbg.warn("careful")
    assert(contains(lines, "[trace] trace\t1"))
    assert(contains(lines, "[info] hello\t42"))
    assert(contains(lines, '"a" = 1'))
    assert(contains(lines, "[warn] careful"))

    dbg.setLevel("warn")
    assert(dbg.getLevel() == "warn")
    dbg.info("hidden")
    dbg.warn("visible")
    assert(not contains(lines, "hidden"))
    assert(contains(lines, "visible"))
    dbg.setLevel("trace")
    expectError(function() dbg.setLevel("loud") end, "unknown log level")

    dbg.log("error", "plain error log")
    expectError(function() dbg.error("boom", "extra") end, "boom")
    assert(contains(lines, "[error] boom\textra"))

    local before = #lines
    assert(dbg.assert(true, "never") == true)
    expectError(function() dbg.assert(false, "assert boom") end, "assert boom")
    assert(contains(lines, "[error] assert boom"))

    local ok, value, second = dbg.call(function(a, b) return a + b, a * b end, 3, 4)
    assert(ok == true and value == 7 and second == 12)
    local failed, message = dbg.call(function() error("call boom") end)
    assert(failed == false and tostring(message):find("call boom", 1, true))
    assert(contains(lines, "call boom"))

    local tb = dbg.traceback()
    assert(type(tb) == "string" and #tb > 0)
    dbg.setSink(nil)

    -- Clock and frame counter.
    local time0 = dbg.getTime()
    local frame0 = dbg.getFrame()
    dbg.update(0.25)
    assert(math.abs(dbg.getTime() - time0 - 0.25) < 1e-9)
    assert(dbg.getFrame() == frame0 + 1)
    expectError(function() dbg.update(-1) end, "at least 0")
    expectError(function() dbg.update(math.huge) end, "finite")

    -- Spans and events.
    local span = dbg.beginSpan("work", { category = "test", fields = { a = 1 } })
    assert(span:isFinished() == false)
    assert(span:getElapsed() >= 0)
    span:finish({ b = 2 })
    assert(span:isFinished() == true)
    expectError(function() span:finish() end, "already finished")
    local spanText = dbg.pretty(span)
    assert(type(spanText) == "string")

    local r1, r2 = dbg.span("wrapper", function(x) return x, x * 2 end, 5)
    assert(r1 == 5 and r2 == 10)
    expectError(function()
        dbg.span("failing", function() error("span boom") end)
    end, "span boom")
    dbg.event("instant", { category = "test", fields = { ok = true } })

    -- Providers and questions.
    local player = { x = 10, y = 20, hp = 100 }
    dbg.provide("player", function()
        return { x = player.x, y = player.y, hp = player.hp }
    end, { description = "player state", group = "game" })
    expectError(function() dbg.provide("player", function() end) end, "already exists")
    dbg.provide("broken", function() error("provider boom") end)

    dbg.question("nearest", function(args)
        return { x = player.x, y = player.y, maxDistance = args and args.maxDistance or 0 }
    end, { description = "nearest target", args = "{ maxDistance?: number }" })
    expectError(function() dbg.question("nearest", function() end) end, "already exists")
    local answer = dbg.ask("nearest", { maxDistance = 50 })
    assert(answer.x == 10 and answer.maxDistance == 50)
    expectError(function() dbg.ask("missing") end, "unknown debug question")
    dbg.unprovide("broken")
    dbg.unquestion("nearest")
    expectError(function() dbg.unprovide("missing") end, "unknown debug provider")
    expectError(function() dbg.unquestion("missing") end, "unknown debug question")

    dbg.provide("broken", function() error("provider boom") end)
    dbg.question("nearest", function(args)
        return { x = player.x, maxDistance = args and args.maxDistance or 0 }
    end)

    -- Captures.
    assert(dbg.isCapturing() == false)
    assert(dbg.getActiveCapture() == nil)
    expectError(function() dbg.endCapture() end, "no active debug capture")

    local logCountBefore = #lines
    local capture = dbg.startCapture({
        name = "smoke",
        providers = { "player", "broken" },
        maxSamples = 4,
        includeLogs = true,
        includeTraces = true,
    })
    assert(dbg.isCapturing() == true)
    assert(capture:isActive() == true)
    assert(capture:getId() > 0)
    expectError(function() dbg.startCapture({}) end, "already active")
    dbg.info("captured log message")
    local span2 = dbg.beginSpan("captured span", { category = "capture" })
    span2:finish({ result = "ok" })
    player.x = 25
    local index = capture:snapshot("moved")
    assert(index == 2)
    expectError(function() capture:snapshot(5) end, "label must be a string")
    player.hp = 75
    local data = capture:getData()
    assert(data.name == "smoke" and #data.samples >= 2)
    assert(data.samples[1].label == "start")
    assert(data.samples[1].values.player.x == 10)
    assert(data.samples[2].values.player.x == 25)
    assert(data.samples[1].errors and data.samples[1].errors.broken:find("provider boom", 1, true))
    local sample = capture:getSample(2)
    assert(sample.index == 2 and sample.label == "moved")
    expectError(function() capture:getSample(999) end, "out of range")
    capture:finish("done")
    assert(dbg.isCapturing() == false)
    assert(capture:isActive() == false)
    assert(#data.logs >= 1 and data.logs[1].message == "captured log message")
    assert(#data.traces >= 1)
    local summary = capture:getSummary()
    local finishedData = capture:getData()
    assert(summary.id == capture:getId() and summary.name == "smoke")
    assert(summary.reason == "done" and summary.sampleCount == #finishedData.samples)
    assert(finishedData.samples[#finishedData.samples].label == "end")
    assert(dbg.getCapture(capture:getId()) ~= nil)
    local listed = dbg.listCaptures()
    assert(#listed >= 1 and listed[#listed].id == capture:getId())
    expectError(function() capture:finish() end, "not active")
    assert(dbg.removeCapture(capture:getId()) == true)
    assert(dbg.getCapture(capture:getId()) == nil)
    assert(dbg.removeCapture(capture:getId()) == false)

    -- Auto sampling and manual endCapture.
    dbg.provide("counter", function() return { value = player.x } end)
    local auto = dbg.startCapture({ providers = { "counter" }, autoSample = true, sampleEvery = 2, maxSamples = 3 })
    dbg.update(1 / 60) -- delta 1, no sample
    assert(auto:getSummary().sampleCount == 1)
    dbg.update(1 / 60) -- delta 2, sample 2
    assert(auto:getSummary().sampleCount == 2)
    player.x = 99
    dbg.update(1 / 60) -- delta 3, no sample
    assert(auto:getSummary().sampleCount == 2)
    dbg.update(1 / 60) -- delta 4, sample 3 reaches max
    assert(auto:getSummary().sampleCount == 3)
    dbg.update(1 / 60) -- full, skipped
    assert(auto:getSummary().sampleCount == 3)
    expectError(function() auto:snapshot("over") end, "sample limit reached")
    local ended = dbg.endCapture()
    assert(ended:getId() == auto:getId())
    assert(dbg.isCapturing() == false)
    assert(auto:getSummary().sampleCount == 3)
    -- Active capture cannot be removed.
    local active = dbg.startCapture({ providers = { "counter" } })
    expectError(function() dbg.removeCapture(active:getId()) end, "cannot remove an active")
    expectError(function() dbg.startCapture({ providers = { "missing" } }) end, "unknown debug provider")
    expectError(function() dbg.startCapture({ bogus = true }) end, "unknown startCapture field")
    expectError(function() dbg.startCapture({ maxSamples = 0 }) end, "at least 1")
    dbg.endCapture(active)
    dbg.removeCapture(active:getId())
    dbg.removeCapture(auto:getId())
    dbg.unprovide("counter")
    expectError(function() dbg.provide("", function() end) end, "non-empty")
    expectError(function() dbg.question("", function() end) end, "non-empty")
    dbg.unprovide("player")
    dbg.unprovide("broken")
    dbg.unquestion("nearest")

    -- HTTP server lifecycle (desktop) and unavailable stub (web).
    if love.system.getOS() ~= "Web" then
        expectError(function() dbg.startServer({ bogus = true }) end, "unknown startServer field")
        expectError(function() dbg.startServer({ host = "8.8.8.8" }) end, "host must be")
        expectError(function() dbg.startServer({ host = "0.0.0.0" }) end, "allowRemote")
        expectError(function() dbg.startServer({ port = 70000 }) end, "port must be")
        local server = dbg.startServer({ quiet = true })
        assert(type(server.getURL) == "function")
        local url = server:getURL()
        assert(url:match("^http://127%.0%.0%.1:%d+/$"), "unexpected URL: " .. tostring(url))
        assert(server:getPort() > 0)
        assert(server:isRunning() == true)
        server:stop()
        assert(server:isRunning() == false)
        server = nil
        collectgarbage()
    else
        expectError(function() dbg.startServer({}) end, "not available on the web")
    end

    -- Debug UI in attached and owned modes.
    local UI = dbg.UI
    assert(UI.isEnabled() == false)
    assert(UI.isVisible() == false)
    expectError(function() UI.setVisible(true) end, "not enabled")
    expectError(function() UI.beginFrame(1 / 60) end, "not enabled")
    expectError(function() UI.draw() end, "not enabled")
    expectError(function() UI.render() end, "not enabled")
    local gui = lovex.gui.imgui.new({ input = false })
    UI.enable({ imgui = gui })
    assert(UI.isEnabled() == true and UI.isVisible() == true)
    expectError(function() UI.beginFrame(1 / 60) end, "owned imgui context")
    expectError(function() UI.render() end, "owned imgui context")
    expectError(function() UI.draw() end, "active lovex.gui.imgui frame")
    UI.setVisible(false)
    assert(UI.isVisible() == false)
    UI.toggle()
    assert(UI.isVisible() == true)
    gui:beginFrame(1 / 60)
    UI.draw()
    gui:render()
    UI.disable()
    assert(UI.isEnabled() == false)
    gui = nil
    collectgarbage()

    expectError(function() UI.enable({ theme = "neon" }) end, "theme")
    expectError(function() UI.enable({ imgui = "nope" }) end, "lovex.gui.imgui.Context")
    UI.enable({ theme = "dark", window = { title = "Debug Test", x = 8, y = 8, width = 360, height = 260 } })
    assert(UI.isEnabled() == true)
    expectError(function() UI.draw() end, "attached imgui context")
    expectError(function() UI.render() end, "before UI.beginFrame")
    UI.beginFrame(1 / 60)
    expectError(function() UI.beginFrame(1 / 60) end, "already active")
    UI.render()
    UI.setVisible(false)
    UI.beginFrame(1 / 60)
    UI.render()
    UI.setVisible(true)
    UI.disable()

    -- Scripted terminal REPL and breakpoints.
    expectError(function() dbg.REPL.enable({ bogus = true }) end, "unknown REPL.enable field")
    expectError(function() dbg.REPL.enable({ color = "rainbow" }) end, "color must be")
    local inputs = {}
    local outputs = {}
    local consumed = 0
    local function queue(text) inputs[#inputs + 1] = text end
    local function inputCallback()
        consumed = consumed + 1
        return table.remove(inputs, 1) or "c"
    end
    local function outputCallback(line) outputs[#outputs + 1] = line end
    dbg.REPL.enable({ input = inputCallback, output = outputCallback, color = "never", breakOnAssert = true, breakOnError = true })
    assert(dbg.REPL.isEnabled() == true)
    expectError(function() dbg.REPL.enter(0) end, "positive integer")

    local result
    local function stepper(a)
        local b = a + 1
        dbg.breakpoint("step", true)
        b = b + 10
        return b
    end

    queue("l")
    queue("u")
    queue("d")
    queue("t")
    queue("w 0")
    queue("h")
    queue("mystery")
    queue("p (")
    queue("p a")
    queue("e b = 40")
    queue("p b")
    queue("s")
    queue("p b")
    queue("n")
    queue("p b")
    queue("c")
    result = stepper(4)
    assert(result == 50, "stepping/eval result: " .. tostring(result))
    assert(#inputs == 0, "not all REPL commands were consumed")
    assert(joinContains(outputs, "stopped: step"))
    assert(joinContains(outputs, "a => 4"))
    assert(joinContains(outputs, "b => 40"))
    assert(joinContains(outputs, "b => 50"))
    assert(joinContains(outputs, "Inspecting frame"))
    assert(joinContains(outputs, "c(ontinue)"))
    assert(joinContains(outputs, "Error: unknown command"))
    assert(joinContains(outputs, "Error:"))
    assert(joinContains(outputs, "    x = 1") == false) -- where output uses numbered source lines
    local stops = 0
    for _, line in ipairs(outputs) do
        if line:find("stopped: ", 1, true) then stops = stops + 1 end
    end
    assert(stops == 3, "expected breakpoint, step and next stops, got " .. stops)
    assert(joinContains(outputs, "stopped: next"))

    -- False condition does not pause or consume input.
    local consumedBefore = consumed
    dbg.breakpoint("skipped", false)
    assert(consumed == consumedBefore)

    -- Manual entry.
    queue("c")
    local function manualEntry()
        dbg.REPL.enter()
        return 7
    end
    assert(manualEntry() == 7)
    assert(joinContains(outputs, "stopped: manual"))

    -- Assert/error break hooks.
    queue("c")
    expectError(function() dbg.assert(false, "assert repl") end, "assert repl")
    assert(joinContains(outputs, "stopped: assert"))
    queue("c")
    expectError(function() dbg.error("error repl") end, "error repl")
    assert(joinContains(outputs, "stopped: error"))

    local consumedBeforeDisabled = consumed
    dbg.setBreakOnAssert(false)
    dbg.setBreakOnError(false)
    expectError(function() dbg.assert(false, "quiet assert") end, "quiet assert")
    expectError(function() dbg.error("quiet error") end, "quiet error")
    assert(consumed == consumedBeforeDisabled)

    dbg.REPL.disable()
    assert(dbg.REPL.isEnabled() == false)
    local outputCount = #outputs
    dbg.breakpoint("disabled")
    assert(#outputs == outputCount, "disabled REPL must not prompt")

    print("LOVEX_DEBUG_TEST_OK")
    love.event.quit()
end
