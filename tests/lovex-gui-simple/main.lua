-- lovex.gui.simple smoke test: object lifecycle, forms, values, validation and separators.

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error at " .. debug.traceback())
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

function love.load()
    local simple = lovex.gui.simple
    assert(type(simple) == "table")
    assert(type(simple.new) == "function")
    assert(type(simple.separator) == "function")
    assert(type(lovex.gui.update) == "function")
    assert(type(lovex.gui.render) == "function")
    assert(lovex.imgui == nil)

    -- No GUI instances: module update/render are harmless no-ops.
    lovex.gui.update(1 / 60)
    lovex.gui.render()

    expectError(function() simple.new({ theme = "nope" }) end, "theme")
    expectError(function() simple.new({ fontSize = 0 }) end, "fontSize")
    expectError(function() simple.new({ input = "yes" }) end, "input")
    expectError(function() simple.new({ bogus = true }) end, "unknown setting")
    expectError(function() simple.new({ font = "missing-font.ttf" }) end, "font")
    expectError(function() simple.new(5) end, "settings must be a table")

    local gui = simple.new({ input = false, theme = "dark", fontSize = 18 })
    assert(gui.update == nil and gui.render == nil)

    -- Lifecycle: module update opens frames, form submits, module render ends them.
    expectError(function() gui:form({}) end, "lovex.gui.update()")
    expectError(function() lovex.gui.render() end, "lovex.gui.update()")
    expectError(function() lovex.gui.update(0) end, "positive finite")
    expectError(function() lovex.gui.update(1 / 0) end, "positive finite")
    expectError(function() lovex.gui.update("x") end, "positive finite")

    lovex.gui.update(1 / 60)
    expectError(function() lovex.gui.update(1 / 60) end, "already active")
    expectError(function() gui:form(5) end, "t must be a table")
    expectError(function() gui:form({}, 5) end, "settings must be a table")
    expectError(function() gui:form({}, { bogus = true }) end, "unknown setting 'bogus'")
    expectError(function() gui:form({}, { id = "" }) end, "non-empty string")
    expectError(function() gui:form({}, { x = "bad" }) end, "finite number")
    expectError(function() gui:form({}, { values = 5 }) end, "values' must be a table")

    local sep = simple.separator()
    local form = {
        "Simple GUI smoke",
        { "Status", "ready" },
        sep,
        { "Enabled", "checkbox", "enabled" },
        { "Secondary", { "checkbox", value = true }, "secondary" },
        { "Alpha", { "slider", min = 0, max = 1 }, "alpha" },
        { "Count", { "sliderInt", min = 0, max = 10 }, "count" },
        { "Drag", { "drag", min = 0, max = 100, speed = 1, format = "%.0f" }, "drag" },
        { "Step", { "inputInt", step = 2, fastStep = 20 }, "step" },
        { "Float", { "inputFloat", step = 0.1, format = "%.2f" }, "float" },
        { "Name", "inputText", "name" },
        { "Notes", { "inputTextMultiline", width = 120, height = 40 }, "notes" },
        { "Quality", { "combo", items = { "Low", "Medium", "High" } }, "quality" },
        sep,
        "Footer",
    }

    local result = gui:form(form, { id = "main", title = "Simple smoke", x = 8, y = 8, width = 460, height = 420 })
    assert(result.enabled == false)
    assert(result.secondary == true)
    assert(result.alpha == 0)
    assert(result.count == 0)
    assert(result.drag == 0)
    assert(result.step == 0)
    assert(result.float == 0)
    assert(result.name == "")
    assert(result.notes == "")
    assert(result.quality == 1)
    assert(result.Status == nil and result.Footer == nil)

    -- A supplied values table overrides stored values for that call without being mutated.
    local supplied = {
        enabled = true,
        secondary = false,
        alpha = 0.5,
        count = 3,
        drag = 12.5,
        step = 7,
        float = 1.25,
    }
    supplied.name = "player"
    supplied.notes = "line"
    supplied.quality = 2
    supplied.ignored = "kept out"
    local override = gui:form(form, { id = "override", values = supplied })
    assert(override.enabled == true and override.secondary == false)
    assert(override.alpha == 0.5 and override.count == 3 and override.drag == 12.5)
    assert(override.step == 7 and override.float == 1.25)
    assert(override.name == "player" and override.notes == "line" and override.quality == 2)
    assert(override.ignored == nil)
    assert(supplied.enabled == true and supplied.alpha == 0.5 and supplied.ignored == "kept out",
        "form must not mutate the supplied values table")
    override.enabled = false

    -- Multiple forms in one frame have independent state and ids.
    local a = gui:form({ { "Flag", "checkbox", "flag" } }, { id = "a" })
    local b = gui:form({ { "Flag", { "checkbox", value = true }, "flag" } }, { id = "b" })
    assert(a.flag == false and b.flag == true)
    expectError(function()
        gui:form({ { "Flag", "checkbox", "flag" } }, { id = "a" })
    end, "duplicate form id 'a'")

    -- Schema and value validation.
    local invalidRows = {
        {
            { "A", "checkbox", "dup" },
            { "B", "checkbox", "dup" },
        },
        { { "A", "nope", "x" } },
        { { "A", { "slider", min = 0, max = 1, bogus = true }, "x" } },
        { { "A", { "slider", max = 1 }, "x" } },
        { { "A", { "slider", min = 2, max = 1 }, "x" } },
        { { "A", { "sliderInt", min = 0.5, max = 2 }, "x" } },
        { { "A", { "drag", min = 0, max = 1 }, "x" } },
        { { "A", { "drag", min = 0, max = 1, speed = 0 }, "x" } },
        { { "A", { "combo" }, "x" } },
        { { "A", { "combo", items = {} }, "x" } },
        { { "A", { "combo", items = { "A", "B" }, value = 3 }, "x" } },
        { { "A", { "slider", min = 0, max = 1, value = "bad" }, "x" } },
        { { "A", { "slider", 0, 1 }, "x" } },
        { { "A", "checkbox", "" } },
        { { "A", "checkbox", "x", "extra" } },
        { { "A" } },
        { { "A", 5 } },
        { 5 },
    }
    local messages = {
        "duplicate variable 'dup'",
        "unknown control 'nope'",
        "unknown option 'bogus'",
        "requires option 'min'",
        "min must be less than max",
        "must be a 32-bit integer",
        "requires option 'speed'",
        "option 'speed' must be greater than zero",
        "requires option 'items'",
        "must not be empty",
        "value for 'x' must be between 1 and 2",
        "must be a finite number",
        "control spec must be a control name followed by named options",
        "variable name must be a non-empty string",
        "must be a string, { label, text } or { label, controlSpec, varName }",
        "must be a string, { label, text } or { label, controlSpec, varName }",
        "static text must be a string",
        "must be a string, { label, text } or { label, controlSpec, varName }",
    }
    for i, row in ipairs(invalidRows) do
        expectError(function() gui:form(row, { id = "invalid_" .. i }) end, messages[i])
    end
    expectError(function()
        gui:form({ { "A", "checkbox", "x" } }, { id = "badvalue", values = { x = "yes" } })
    end, "value for 'x' must be a boolean")

    lovex.gui.render()
    expectError(function() gui:form({}) end, "lovex.gui.update()")
    expectError(function() lovex.gui.render() end, "lovex.gui.update()")

    -- Stored values persist across frames; mutating a returned table does not change them.
    lovex.gui.update(1 / 60)
    local persisted = gui:form(form, { id = "override" })
    assert(persisted.enabled == true and persisted.secondary == false)
    assert(persisted.alpha == 0.5 and persisted.name == "player" and persisted.quality == 2)
    lovex.gui.render()

    -- Hidden variables keep their stored values until they reappear in the schema.
    lovex.gui.update(1 / 60)
    local hidden = gui:form({ { "Other", "checkbox", "other" } }, { id = "override" })
    assert(hidden.other == false and hidden.enabled == nil)
    lovex.gui.render()

    lovex.gui.update(1 / 60)
    local visible = gui:form({ { "Enabled", "checkbox", "enabled" } }, { id = "override" })
    assert(visible.enabled == true)
    lovex.gui.render()

    -- Changing a variable's control type resets its stored value to the new fallback.
    lovex.gui.update(1 / 60)
    local typed = gui:form({ { "Value", { "slider", min = 0, max = 10, value = 5 }, "value" } }, { id = "typed" })
    assert(typed.value == 5)
    lovex.gui.render()

    lovex.gui.update(1 / 60)
    local retyped = gui:form({ { "Value", { "checkbox", value = true }, "value" } }, { id = "typed" })
    assert(retyped.value == true)
    lovex.gui.render()

    -- Module update/render drive every live SimpleGui instance.
    local second = simple.new({ input = false, theme = "light" })
    lovex.gui.update(1 / 60)
    local mainValue = gui:form({ { "Flag", "checkbox", "same" } }, { id = "shared" })
    local secondValue = second:form({ { "Flag", { "checkbox", value = true }, "same" } }, { id = "shared" })
    assert(mainValue.same == false and secondValue.same == true)
    lovex.gui.render()

    second = nil
    collectgarbage()
    gui = nil
    collectgarbage()

    -- After all instances are collected, module update/render are no-ops again.
    lovex.gui.update(1 / 60)
    lovex.gui.render()

    print("LOVEX_GUI_SIMPLE_TEST_OK")
    love.event.quit()
end
