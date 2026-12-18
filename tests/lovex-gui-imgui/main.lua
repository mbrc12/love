-- lovex.gui.imgui smoke test: context lifecycle, widgets, and screen-space render path.

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error at " .. debug.traceback())
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

function love.load()
    assert(type(lovex.gui) == "table")
    assert(type(lovex.gui.simple) == "table")
    assert(type(lovex.gui.simple.new) == "function")
    assert(type(lovex.gui.imgui) == "table")
    assert(type(lovex.gui.imgui.new) == "function")
    assert(lovex.imgui == nil)

    expectError(function() lovex.gui.imgui.new({ theme = "nope" }) end, "theme")
    expectError(function() lovex.gui.imgui.new({ fontSize = 0 }) end, "fontSize")
    expectError(function() lovex.gui.imgui.new({ input = "yes" }) end, "input")
    expectError(function() lovex.gui.imgui.new({ font = "missing-font.ttf" }) end, "font")

    local gui = lovex.gui.imgui.new()
    assert(gui:isInputEnabled())
    assert(gui:isFrameActive() == false)

    expectError(function() gui:render() end, "before beginFrame")
    expectError(function() gui:text("outside") end, "between beginFrame")

    gui:beginFrame(1 / 60)
    assert(gui:isFrameActive())
    expectError(function() gui:beginFrame(1 / 60) end, "already active")
    expectError(function() gui:beginFrame(0) end, "positive")
    expectError(function() gui:beginFrame(1 / 0) end, "finite")

    local width, height = gui:getDisplaySize()
    assert(width > 0 and height > 0, "display size should follow the window")

    gui:text("imgui smoke")
    gui:textWrapped("wrapped text")
    gui:textColored({ r = 1, g = 0.5, b = 0.25, a = 1 }, "colored")
    gui:labelText("label", "value")
    gui:bulletText("bullet")
    gui:separator()
    gui:separatorText("section")
    gui:spacing()
    gui:newLine()
    gui:sameLine()
    gui:dummy(4, 4)
    gui:indent(4)
    gui:unindent(4)
    gui:beginGroup()
    gui:alignTextToFramePadding()
    gui:endGroup()
    gui:setNextItemWidth(120)
    gui:pushItemWidth(100)
    gui:popItemWidth()
    gui:pushTextWrapPos(200)
    gui:popTextWrapPos()
    gui:pushStyleColor("button", { 0.2, 0.4, 0.8, 1 })
    gui:popStyleColor()

    local visible, open = gui:beginWindow("Smoke", {
        x = 8, y = 8, width = 320, height = 300, open = true,
        noResize = true, noCollapse = true, always = true,
    })
    assert(visible and open)
    if visible then
        gui:text("Runtime tools")

        local clicked = gui:button("Pause")
        assert(clicked == false)
        assert(gui:smallButton("Small") == false)
        assert(gui:invisibleButton("invisible", 12, 12) == false)
        assert(gui:radioButton("radio", false) == false)
        assert(gui:selectable("row", false) == false)

        local changed, checked = gui:checkbox("enabled", false)
        assert(changed == false and checked == false)

        changed, speed = gui:slider("Speed", 1.5, 0, 10)
        assert(changed == false and speed == 1.5)
        changed, count = gui:sliderInt("Count", 3, 0, 8)
        assert(changed == false and count == 3)
        changed, dragged = gui:drag("Drag", 2.5, 0.1, 0, 5)
        assert(changed == false and dragged == 2.5)
        changed, number = gui:inputInt("Number", 7)
        assert(changed == false and number == 7)
        changed, float = gui:inputFloat("Float", 0.25, 0.1, "%.2f")
        assert(changed == false and float == 0.25)
        changed, name = gui:inputText("Name", "hello")
        assert(changed == false and name == "hello")
        changed, notes = gui:inputTextMultiline("Notes", "line", 100, 40)
        assert(changed == false and notes == "line")
        changed, choice = gui:combo("Choice", 2, { "one", "two", "three" })
        assert(changed == false and choice == 2)

        local colorChanged, color = gui:colorEdit("Tint", { r = 0.25, g = 0.5, b = 0.75, a = 0.5 }, {
            alpha = true, inputs = false, picker = true, width = 120,
        })
        assert(colorChanged == false and math.abs(color.r - 0.25) < 1e-5 and
            math.abs(color.g - 0.5) < 1e-5 and math.abs(color.b - 0.75) < 1e-5 and
            math.abs(color.a - 0.5) < 1e-5)
        expectError(function() gui:colorEdit("Bad color", "nope") end, "color")
        expectError(function() gui:colorEdit("Bad alpha", { 1, 0, 0, 1 }, { alpha = "yes" }) end, "alpha")
        expectError(function() gui:colorEdit("Bad width", { 1, 0, 0, 1 }, { width = 0 }) end, "width")

        gui:progressBar(0.5, 100, 8, "50%")
        gui:plotLines("lines", { 1, 2, 1.5, 3 })
        gui:plotHistogram("histogram", { 1, 3, 2 }, { scaleMin = 0, scaleMax = 4, overlay = "hist" })
        gui:setTooltip("tooltip")

        if gui:collapsingHeader("Header", { defaultOpen = true }) then
            gui:text("inside header")
        end
        if gui:treeNode("Tree") then
            gui:text("inside tree")
            gui:treePop()
        end

        gui:beginDisabled(true)
        gui:button("Disabled")
        gui:endDisabled()

        if gui:beginMenuBar() then
            if gui:beginMenu("Menu") then
                gui:menuItem("Item", "Ctrl+I", false, true)
                gui:endMenu()
            end
            gui:endMenuBar()
        end
    end
    gui:endWindow()

    local child = gui:beginChild("child", 120, 60, { border = true })
    if child then
        gui:text("inside child")
    end
    gui:endChild()

    -- Rendering ignores a game camera transform and restores it afterwards.
    love.graphics.push()
    love.graphics.translate(100, 50)
    love.graphics.scale(2, 2)
    gui:render()
    love.graphics.pop()

    assert(gui:isFrameActive() == false)
    expectError(function() gui:render() end, "before beginFrame")

    -- render always targets the root screen and restores an active canvas.
    local canvas = love.graphics.newCanvas(64, 64)
    love.graphics.setCanvas(canvas)
    gui:beginFrame(1 / 60)
    gui:beginWindow("Root target", { noTitleBar = true })
    gui:text("root")
    gui:endWindow()
    gui:render()
    assert(love.graphics.getCanvas() == canvas, "render must restore the active canvas")
    love.graphics.setCanvas()

    -- A second context stays independent; input can be disabled and re-enabled.
    local second = lovex.gui.imgui.new({ input = false, theme = "light", fontSize = 20 })
    assert(second:isInputEnabled() == false)
    second:beginFrame()
    second:beginWindow("Second", { noTitleBar = true })
    second:text("second")
    second:endWindow()
    second:render()
    second:setInputEnabled(true)
    assert(second:isInputEnabled())
    second:setInputEnabled(false)
    assert(second:isInputEnabled() == false)
    second = nil
    collectgarbage()

    gui:setInputEnabled(false)
    assert(gui:isInputEnabled() == false)
    gui:setInputEnabled(true)
    assert(gui:isInputEnabled())

    -- A frame must be drained before destroying the context.
    gui = nil
    collectgarbage()

    print("LOVEX_GUI_IMGUI_TEST_OK")
    love.event.quit()
end
