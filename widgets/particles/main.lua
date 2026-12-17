local Config = require("widgets.particles.config")
local Preview = require("widgets.particles.preview")
local Browser = require("widgets.particles.browser")

local INSPECTOR_W = 420
local TOOLBAR_H = 48
local PAD = 10
local LABEL_W = 168
local CONTROL_W = INSPECTOR_W - PAD * 2 - LABEL_W - 8
local HALF_W = (CONTROL_W - 6) / 2

local gui
local preview
local browser
local cfg
local exportOpen = false
local includeDefaults = false
local copiedUntil = 0
local previewValid = false
local previewError = "no texture loaded"
local layout = { W = 1280, H = 800, px = INSPECTOR_W, py = TOOLBAR_H, pw = 860, ph = 752 }
local pendingDt = nil
local exportShown = ""
local exportKey = nil

local function clamp(value, low, high)
    return math.max(low, math.min(high, value))
end

local function colorToNamed(color)
    return { r = color[1] or 0, g = color[2] or 0, b = color[3] or 0, a = color[4] or 1 }
end

local function namedToColor(color)
    return {
        clamp(color.r or 0, 0, 1),
        clamp(color.g or 0, 0, 1),
        clamp(color.b or 0, 0, 1),
        clamp(color.a == nil and 1 or color.a, 0, 1),
    }
end

local function openTexture(path)
    cfg.builtin = false
    cfg.texture = path
    local width, height = preview:loadTexture(path)
    if width and height then
        cfg.source.x, cfg.source.y, cfg.source.w, cfg.source.h = 0, 0, width, height
        cfg.offset.x, cfg.offset.y = width / 2, height / 2
    end
end

local function useDefaultSprite()
    local _, width, height = Preview.getDefaultImage()
    cfg.builtin = true
    cfg.texture = ""
    cfg.source = { x = 0, y = 0, w = width, h = height }
    cfg.offset = { x = width / 2, y = height / 2 }
end

local function labelRow(id, label, fn)
    gui:alignTextToFramePadding()
    gui:text(label)
    gui:sameLine(LABEL_W)
    gui:setNextItemWidth(CONTROL_W)
    return fn(id)
end

local function dragRow(id, label, value, speed, min, max, format)
    return labelRow(id, label, function(widgetId)
        return gui:drag("##" .. widgetId, value, speed, min, max, format or "%.3f")
    end)
end

local function sliderRow(id, label, value, min, max, format)
    return labelRow(id, label, function(widgetId)
        return gui:slider("##" .. widgetId, value, min, max, format)
    end)
end

local function inputIntRow(id, label, value, step, fastStep)
    return labelRow(id, label, function(widgetId)
        return gui:inputInt("##" .. widgetId, value, step or 1, fastStep or 10)
    end)
end

local function comboRow(id, label, current, items)
    return labelRow(id, label, function(widgetId)
        return gui:combo("##" .. widgetId, current, items)
    end)
end

local function checkboxRow(id, label, value)
    return labelRow(id, label, function(widgetId)
        return gui:checkbox("##" .. widgetId, value)
    end)
end

local function rangeRow(id, label, pair, minValue, maxValue, speed, format)
    gui:alignTextToFramePadding()
    gui:text(label)
    gui:sameLine(LABEL_W)
    gui:setNextItemWidth(HALF_W)
    local changedMin, minNew = gui:drag("##" .. id .. "Min", pair[1], speed, minValue, maxValue, format or "%.3f")
    gui:sameLine()
    gui:setNextItemWidth(HALF_W)
    local changedMax, maxNew = gui:drag("##" .. id .. "Max", pair[2], speed, minValue, maxValue, format or "%.3f")

    if changedMin then
        minNew = clamp(minNew, minValue, maxValue)
        pair[1] = minNew
        if pair[2] < minNew then
            pair[2] = minNew
        end
    end
    if changedMax then
        maxNew = clamp(maxNew, minValue, maxValue)
        pair[2] = maxNew
        if pair[1] > maxNew then
            pair[1] = maxNew
        end
    end
end

local function pairIndicesRow(id, label, tableValue, indexA, indexB, minValue, maxValue, speed, format)
    gui:alignTextToFramePadding()
    gui:text(label)
    gui:sameLine(LABEL_W)
    gui:setNextItemWidth(HALF_W)
    local changedMin, minNew = gui:drag("##" .. id .. "Min", tableValue[indexA], speed, minValue, maxValue, format or "%.3f")
    gui:sameLine()
    gui:setNextItemWidth(HALF_W)
    local changedMax, maxNew = gui:drag("##" .. id .. "Max", tableValue[indexB], speed, minValue, maxValue, format or "%.3f")

    if changedMin then
        minNew = clamp(minNew, minValue, maxValue)
        tableValue[indexA] = minNew
        if tableValue[indexB] < minNew then
            tableValue[indexB] = minNew
        end
    end
    if changedMax then
        maxNew = clamp(maxNew, minValue, maxValue)
        tableValue[indexB] = maxNew
        if tableValue[indexA] > maxNew then
            tableValue[indexA] = maxNew
        end
    end
end

local function section(id, title)
    return gui:collapsingHeader(id .. "##section", { defaultOpen = true })
end

local function drawToolbar(W)
    gui:beginWindow("##toolbar", {
        x = 0,
        y = 0,
        width = W,
        height = TOOLBAR_H,
        noTitleBar = true,
        noResize = true,
        noMove = true,
        noCollapse = true,
        noScrollbar = true,
        always = true,
    })

    if gui:button(preview.paused and "Play##transport" or "Pause##transport") then
        preview.paused = not preview.paused
    end
    gui:sameLine(0, 6)
    if gui:button("Restart##transport") then
        if previewValid then
            preview:restart(cfg)
        end
    end
    gui:sameLine(0, 12)
    if gui:button("+1##burst") then preview:emit(1) end
    gui:sameLine(0, 4)
    if gui:button("+10##burst") then preview:emit(10) end
    gui:sameLine(0, 4)
    if gui:button("+50##burst") then preview:emit(50) end

    gui:sameLine(0, 16)
    gui:alignTextToFramePadding()
    gui:text("Time")
    gui:sameLine(0, 4)
    gui:setNextItemWidth(100)
    local changedTime, timeScale = gui:slider("##timeScale", preview.timeScale, 0.25, 2.0, "%.2fx")
    if changedTime then
        preview.timeScale = clamp(timeScale, 0.25, 2.0)
    end

    gui:sameLine(0, 12)
    local changedChecker, checker = gui:checkbox("Checker##background", preview.background == "checker")
    if changedChecker then
        preview.background = checker and "checker" or "dark"
    end

    gui:sameLine(0, 12)
    gui:beginDisabled(not previewValid)
    if gui:button(exportOpen and "Close Export##export" or "Export Lua...##export") then
        exportOpen = not exportOpen
    end
    gui:endDisabled()

    gui:sameLine(0, 16)
    gui:alignTextToFramePadding()
    gui:text(string.format("Particles: %d", preview:particleCount()))

    gui:endWindow()
end

local function drawInspector(H)
    gui:beginWindow("##inspector", {
        x = 0,
        y = TOOLBAR_H,
        width = INSPECTOR_W,
        height = math.max(1, H - TOOLBAR_H),
        noTitleBar = true,
        noResize = true,
        noMove = true,
        noCollapse = true,
        always = true,
    })

    gui:text("Particle Editor")
    gui:separator()
    if not previewValid then
        gui:textColored({ 1, 0.44, 0.44, 1 }, previewError or "Invalid configuration")
    end

    if section("sprite", "Sprite") then
        local okInfo = preview.info and preview.info.ok
        if cfg.builtin then
            labelRow("textureInfo", "Texture", function()
                if okInfo then
                    gui:text(string.format("Built-in default  %dx%d", preview.info.width, preview.info.height))
                else
                    gui:text("Built-in default")
                end
            end)
        else
            local changed, text = labelRow("texturePath", "Texture", function()
                return gui:inputText("##texturePath", cfg.texture)
            end)
            if changed then
                openTexture(text)
            end
        end

        gui:alignTextToFramePadding()
        gui:text("")
        gui:sameLine(LABEL_W)
        if gui:button("Browse...##texture") then
            browser:openForConfig(cfg)
        end
        gui:sameLine()
        gui:beginDisabled(cfg.builtin)
        if gui:button("Default sprite##texture") then
            useDefaultSprite()
        end
        gui:endDisabled()

        if okInfo then
            gui:text(string.format("Texture: %dx%d px", preview.info.width, preview.info.height))
        elseif preview.info and preview.info.error then
            gui:textColored({ 1, 0.44, 0.44, 1 }, preview.info.error)
        end

        gui:alignTextToFramePadding()
        gui:text("Source X / W")
        gui:sameLine(LABEL_W)
        gui:setNextItemWidth(HALF_W)
        local changedX, x = gui:inputInt("##srcX", cfg.source.x, 1, 10)
        gui:sameLine()
        gui:setNextItemWidth(HALF_W)
        local changedW, w = gui:inputInt("##srcW", cfg.source.w, 1, 10)
        if changedX then cfg.source.x = math.max(0, math.floor(x + 0.5)) end
        if changedW then cfg.source.w = math.max(1, math.floor(w + 0.5)) end

        gui:alignTextToFramePadding()
        gui:text("Source Y / H")
        gui:sameLine(LABEL_W)
        gui:setNextItemWidth(HALF_W)
        local changedY, y = gui:inputInt("##srcY", cfg.source.y, 1, 10)
        gui:sameLine()
        gui:setNextItemWidth(HALF_W)
        local changedH, h = gui:inputInt("##srcH", cfg.source.h, 1, 10)
        if changedY then cfg.source.y = math.max(0, math.floor(y + 0.5)) end
        if changedH then cfg.source.h = math.max(1, math.floor(h + 0.5)) end

        gui:alignTextToFramePadding()
        gui:text("")
        gui:sameLine(LABEL_W)
        gui:beginDisabled(not okInfo)
        if gui:button("Whole image##src") and okInfo then
            local width = math.floor(preview.info.width + 0.5)
            local height = math.floor(preview.info.height + 0.5)
            cfg.source = { x = 0, y = 0, w = width, h = height }
            cfg.offset = { x = width / 2, y = height / 2 }
        end
        gui:endDisabled()
        gui:sameLine()
        if gui:button("Center##offset") then
            cfg.offset.x = cfg.source.w / 2
            cfg.offset.y = cfg.source.h / 2
        end

        gui:alignTextToFramePadding()
        gui:text("Offset X / Y")
        gui:sameLine(LABEL_W)
        gui:setNextItemWidth(HALF_W)
        local changedOX, ox = gui:drag("##offX", cfg.offset.x, 0.5, -4096, 4096, "%.2f")
        gui:sameLine()
        gui:setNextItemWidth(HALF_W)
        local changedOY, oy = gui:drag("##offY", cfg.offset.y, 0.5, -4096, 4096, "%.2f")
        if changedOX then cfg.offset.x = ox end
        if changedOY then cfg.offset.y = oy end

        local changedMax, max = inputIntRow("max", "Max particles", cfg.max, 1, 100)
        if changedMax then cfg.max = clamp(math.floor(max + 0.5), 1, 10000) end
    end

    if section("emission", "Emission") then
        local changedRate, rate = dragRow("emissionRate", "Emission rate", cfg.emissionRate, 1, 0, 1000, "%.1f")
        if changedRate then cfg.emissionRate = clamp(rate, 0, 1000) end

        local infinite = cfg.emitterLifetime < 0
        gui:alignTextToFramePadding()
        gui:text("Emitter lifetime")
        gui:sameLine(LABEL_W)
        local changedInfinite, checked = gui:checkbox("Infinite##emitterInfinite", infinite)
        if changedInfinite then
            if checked then
                cfg.emitterLifetime = -1
            else
                cfg.emitterLifetime = 5.0
            end
            infinite = checked
        end
        gui:sameLine()
        gui:beginDisabled(infinite)
        gui:setNextItemWidth(HALF_W + 10)
        local changedLife, life = gui:drag("##emitterLife", infinite and 5.0 or cfg.emitterLifetime, 0.1, 0, 120, "%.2f")
        gui:endDisabled()
        if changedLife and not infinite then cfg.emitterLifetime = clamp(life, 0, 120) end

        local changedBurst, burst = inputIntRow("emit", "Initial burst", cfg.emit, 1, 10)
        if changedBurst then cfg.emit = clamp(math.floor(burst + 0.5), 0, 1000) end

        local changedAuto, auto = checkboxRow("autoDelete", "Auto delete", cfg.autoDelete)
        if changedAuto then cfg.autoDelete = auto end

        local modeNames = { "top", "bottom", "random" }
        local modeIndex = 1
        for i, name in ipairs(modeNames) do
            if cfg.insertMode == name then
                modeIndex = i
                break
            end
        end
        local changedMode, selectedMode = comboRow("insertMode", "Insert mode", modeIndex, modeNames)
        if changedMode then cfg.insertMode = modeNames[selectedMode] end
    end

    if section("lifetime", "Lifetime and area") then
        rangeRow("lifetime", "Lifetime (s)", cfg.lifetime, 0, 60, 0.05, "%.2f")

        local distributions = Config.distributions()
        local items = {}
        local distIndex = 1
        for i, entry in ipairs(distributions) do
            items[i] = entry[1]
            if entry[1] == cfg.areaSpread.distribution then
                distIndex = i
            end
        end
        local changedDist, selectedDist = comboRow("distribution", "Distribution", distIndex, items)
        if changedDist then cfg.areaSpread.distribution = distributions[selectedDist][1] end

        local isNone = cfg.areaSpread.distribution == "none"
        gui:beginDisabled(isNone)
        gui:alignTextToFramePadding()
        gui:text("Area dx / dy")
        gui:sameLine(LABEL_W)
        gui:setNextItemWidth(HALF_W)
        local changedDx, dx = gui:drag("##areaDx", cfg.areaSpread.dx, 1, 0, 1000, "%.1f")
        gui:sameLine()
        gui:setNextItemWidth(HALF_W)
        local changedDy, dy = gui:drag("##areaDy", cfg.areaSpread.dy, 1, 0, 1000, "%.1f")
        if changedDx then cfg.areaSpread.dx = clamp(dx, 0, 1000) end
        if changedDy then cfg.areaSpread.dy = clamp(dy, 0, 1000) end
        local changedAngle, angle = dragRow("areaAngle", "Area angle (deg)", cfg.areaSpread.angle, 1, 0, 360, "%.1f")
        if changedAngle then cfg.areaSpread.angle = clamp(angle, 0, 360) end
        local changedRelative, relative = checkboxRow("areaRelative", "Direction rel. center", cfg.areaSpread.directionRelativeToCenter)
        if changedRelative then cfg.areaSpread.directionRelativeToCenter = relative end
        gui:endDisabled()
    end

    if section("motion", "Motion") then
        rangeRow("speed", "Speed", cfg.speed, 0, 3000, 1, "%.1f")
        local changedDir, dir = dragRow("direction", "Direction (deg)", cfg.direction, 1, 0, 360, "%.1f")
        if changedDir then cfg.direction = clamp(dir, 0, 360) end
        local changedSpread, spread = dragRow("spread", "Spread (deg)", cfg.spread, 1, 0, 360, "%.1f")
        if changedSpread then cfg.spread = clamp(spread, 0, 360) end

        pairIndicesRow("linearX", "Linear accel X", cfg.linearAcceleration, 1, 3, -5000, 5000, 5, "%.0f")
        pairIndicesRow("linearY", "Linear accel Y", cfg.linearAcceleration, 2, 4, -5000, 5000, 5, "%.0f")
        rangeRow("radial", "Radial accel", cfg.radialAcceleration, -5000, 5000, 5, "%.0f")
        rangeRow("tangential", "Tangential accel", cfg.tangentialAcceleration, -5000, 5000, 5, "%.0f")
        rangeRow("damping", "Linear damping", cfg.linearDamping, 0, 20, 0.1, "%.2f")
    end

    if section("appearance", "Appearance") then
        local removeSize, moveSizeUp, moveSizeDown = nil, nil, nil
        local multipleSizes = #cfg.sizes > 1
        local sizeSliderWidth = multipleSizes and 92 or (CONTROL_W - 2)
        for i = 1, #cfg.sizes do
            gui:alignTextToFramePadding()
            gui:text("Size " .. i)
            gui:sameLine(LABEL_W)
            gui:setNextItemWidth(sizeSliderWidth)
            local changedSize, size = gui:slider("##size" .. i, cfg.sizes[i], 0, 20, "%.2f")
            if changedSize then
                cfg.sizes[i] = clamp(size, 0, 20)
            end
            if multipleSizes then
                gui:sameLine()
                gui:beginDisabled(i == 1)
                if gui:smallButton("Up##sizeUp" .. i) then moveSizeUp = i end
                gui:endDisabled()
                gui:sameLine()
                gui:beginDisabled(i == #cfg.sizes)
                if gui:smallButton("Down##sizeDown" .. i) then moveSizeDown = i end
                gui:endDisabled()
                gui:sameLine()
                if gui:smallButton("X##sizeDel" .. i) then removeSize = i end
            end
        end
        if #cfg.sizes < 8 then
            if gui:button("Add size##sizeAdd") then
                local last = cfg.sizes[#cfg.sizes] or 1
                cfg.sizes[#cfg.sizes + 1] = last > 0 and 0 or 1
            end
        end
        if moveSizeUp and moveSizeUp > 1 then
            cfg.sizes[moveSizeUp - 1], cfg.sizes[moveSizeUp] = cfg.sizes[moveSizeUp], cfg.sizes[moveSizeUp - 1]
        elseif moveSizeDown and moveSizeDown < #cfg.sizes then
            cfg.sizes[moveSizeDown + 1], cfg.sizes[moveSizeDown] = cfg.sizes[moveSizeDown], cfg.sizes[moveSizeDown + 1]
        elseif removeSize then
            table.remove(cfg.sizes, removeSize)
        end
        gui:setNextItemWidth(CONTROL_W)
        gui:plotLines("##sizesPlot", cfg.sizes, { scaleMin = 0, scaleMax = 20, height = 34 })

        local removeTint, moveTintUp, moveTintDown = nil, nil, nil
        local multipleTints = #cfg.tint > 1
        for i = 1, #cfg.tint do
            gui:alignTextToFramePadding()
            gui:text("Color " .. i)
            gui:sameLine(LABEL_W)
            local colorChanged, color = gui:colorEdit("##tint" .. i, colorToNamed(cfg.tint[i]), {
                alpha = true,
                inputs = false,
                picker = true,
                width = 54,
            })
            if colorChanged then
                cfg.tint[i] = namedToColor(color)
            end
            if multipleTints then
                gui:sameLine()
                gui:beginDisabled(i == 1)
                if gui:smallButton("Up##tintUp" .. i) then moveTintUp = i end
                gui:endDisabled()
                gui:sameLine()
                gui:beginDisabled(i == #cfg.tint)
                if gui:smallButton("Down##tintDown" .. i) then moveTintDown = i end
                gui:endDisabled()
                gui:sameLine()
                if gui:smallButton("X##tintDel" .. i) then removeTint = i end
            end
        end
        if #cfg.tint < 8 then
            if gui:button("Add color##tintAdd") then
                local last = cfg.tint[#cfg.tint] or { 1, 1, 1, 1 }
                cfg.tint[#cfg.tint + 1] = { last[1], last[2], last[3], last[4] or 1 }
            end
        end
        if moveTintUp and moveTintUp > 1 then
            cfg.tint[moveTintUp - 1], cfg.tint[moveTintUp] = cfg.tint[moveTintUp], cfg.tint[moveTintUp - 1]
        elseif moveTintDown and moveTintDown < #cfg.tint then
            cfg.tint[moveTintDown + 1], cfg.tint[moveTintDown] = cfg.tint[moveTintDown], cfg.tint[moveTintDown + 1]
        elseif removeTint then
            table.remove(cfg.tint, removeTint)
        end

        rangeRow("rotation", "Rotation (deg)", cfg.rotation, -3600, 3600, 1, "%.1f")
        rangeRow("spin", "Spin (deg/s)", cfg.spin, -3600, 3600, 1, "%.1f")
        local changedRelRot, relRot = checkboxRow("relativeRotation", "Relative rotation", cfg.relativeRotation)
        if changedRelRot then cfg.relativeRotation = relRot end
    end

    gui:spacing()
    gui:separator()
    gui:textWrapped("Preview only. Copy the exported table as ParticleSystemConfig. Position is set when placing the system in game.")
    gui:endWindow()
end

local function drawExportWindow(W, H)
    if not exportOpen then
        return
    end

    local winW, winH = math.min(760, W - 20), math.min(620, H - 20)
    local visible, open = gui:beginWindow("Export ParticleSystemConfig##exportWindow", {
        x = math.max(0, math.floor((W - winW) / 2)),
        y = math.max(0, math.floor((H - winH) / 2)),
        width = winW,
        height = winH,
        open = true,
    })

    local key = Config.signature(cfg) .. "|" .. tostring(includeDefaults)
    if not open then
        exportKey = nil
        return
    end
    if exportKey ~= key then
        exportShown = Config.serialize(cfg, includeDefaults)
        exportKey = key
    end
    local shown = exportShown
    if open then
        local changed, include = gui:checkbox("Include defaults##export", includeDefaults)
        if changed then
            includeDefaults = include
            exportShown = Config.serialize(cfg, includeDefaults)
            exportKey = Config.signature(cfg) .. "|" .. tostring(includeDefaults)
            shown = exportShown
        end

        if not previewValid then
            gui:textColored({ 1, 0.44, 0.44, 1 }, previewError or "Invalid configuration; export disabled")
        end

        gui:setNextItemWidth(-1)
        gui:inputTextMultiline("##exportText", shown, winW - 34, winH - 120, true)

        gui:beginDisabled(not previewValid)
        if gui:button("Copy Lua##export") then
            love.system.setClipboardText(shown)
            copiedUntil = love.timer.getTime() + 2.0
            print("Copied particle config to clipboard")
        end
        gui:endDisabled()
        gui:sameLine()
        if love.timer.getTime() < copiedUntil then
            gui:textColored({ 0.45, 0.9, 0.55, 1 }, "Copied!")
        end
        gui:sameLine()
        if gui:button("Close##export") then
            exportOpen = false
        end
    end

    gui:endWindow()
    if not open then
        exportOpen = false
    end
end

local function updateUI(dt)
    local W, H = gui:getDisplaySize()
    layout.W, layout.H = W, H
    layout.px, layout.py = INSPECTOR_W, TOOLBAR_H
    layout.pw, layout.ph = math.max(0, W - INSPECTOR_W), math.max(0, H - TOOLBAR_H)

    drawToolbar(W)
    drawInspector(H)
    drawExportWindow(W, H)

    local chosen = browser:draw(gui, W, H)
    if chosen then
        openTexture(chosen)
    end

    local ok, err = preview:apply(cfg)
    previewValid = ok
    previewError = err or preview.error
    preview:update(dt)
end

function love.load()
    cfg = Config.default()
    preview = Preview.new()
    browser = Browser.new()
    gui = lovex.gui.imgui.new({ theme = "dark", fontSize = 16 })
    previewValid = preview:apply(cfg)
    previewError = preview.error or ""
    local W, H = love.graphics.getDimensions()
    layout.W, layout.H = W, H
end

function love.update(dt)
    pendingDt = dt
end

function love.draw()
    local dt = pendingDt
    pendingDt = nil
    if not dt or dt <= 0 or dt ~= dt or dt == math.huge then
        dt = 1 / 60
    end

    gui:beginFrame(dt)
    updateUI(dt)

    local W, H = layout.W, layout.H
    local px, py, pw, ph = layout.px, layout.py, layout.pw, layout.ph

    love.graphics.push()
    love.graphics.origin()
    love.graphics.clear(0.035, 0.040, 0.052, 1)
    if pw > 0 and ph > 0 then
        love.graphics.setScissor(px, py, pw, ph)
        preview:draw(px, py, pw, ph, cfg)
        love.graphics.setScissor()
    end
    love.graphics.pop()

    gui:render()
end

function love.keypressed(key)
    if key == "escape" then
        if browser.open then
            browser.open = false
        elseif exportOpen then
            exportOpen = false
        end
    end
end
