-- Draggable ninepatch demo for lovex.graphics.ninepatch.
-- Run with: ./build/love love/demos/ninepatch
-- Web:      ./build/love --web love/demos/ninepatch
--
-- Art: Parchment GUI by zwonky, CC0, https://opengameart.org/content/parchment-gui

local input = lovex.input

local VIEW_W, VIEW_H = 960, 540
local WINDOW_W, WINDOW_H = 960, 540
local PANEL_SCALE = 2
local MARGIN = 16
local SOURCE = { x = 0, y = 0, w = 48, h = 48 }
local INSETS = { left = 12, top = 12, right = 12, bottom = 12 }
local SIZE_STEP = 48
local HANDLE_HIT = 16
local MIN_W, MAX_W = 288, 528
local MIN_H, MAX_H = 192, 384

local function clamp(value, low, high)
    return math.max(low, math.min(high, value))
end

local function Screen()
    local viewport = lovex.viewport.new(VIEW_W, VIEW_H, { cameraMode = "topleft" })
    viewport:getCanvas():setFilter("nearest", "nearest")

    local panel = love.graphics.newImage("assets/parchment-panels.png")
    panel:setFilter("nearest", "nearest")

    local titleFont = love.graphics.newFont(20)
    local bodyFont = love.graphics.newFont(13)
    local smallFont = love.graphics.newFont(11)

    local rect = { x = 288, y = 150, w = 384, h = 240 }
    local dragging = false
    local grabX, grabY = 0, 0
    local resizing = nil
    local resizeAnchorX, resizeAnchorY = 0, 0
    local hoverCorner = nil

    local drawer = lovex.render.newDraw({
        {
            name = "main",
            viewport = viewport,
            clear = { 0.055, 0.065, 0.09, 1 },
            pointer = true,
        },
    })

    local function pointInPanel(x, y)
        return x >= rect.x and y >= rect.y and x < rect.x + rect.w and y < rect.y + rect.h
    end

    local function cornerAt(x, y)
        local r2 = HANDLE_HIT * HANDLE_HIT
        local function near(px, py)
            local dx, dy = x - px, y - py
            return dx * dx + dy * dy <= r2
        end
        if near(rect.x, rect.y) then return "tl" end
        if near(rect.x + rect.w, rect.y) then return "tr" end
        if near(rect.x, rect.y + rect.h) then return "bl" end
        if near(rect.x + rect.w, rect.y + rect.h) then return "br" end
        return nil
    end

    local function snapSize(value, low, high)
        local snapped = math.floor((value + SIZE_STEP / 2) / SIZE_STEP) * SIZE_STEP
        return clamp(snapped, low, high)
    end

    local function clampPanel()
        rect.x = clamp(rect.x, MARGIN, VIEW_W - MARGIN - rect.w)
        rect.y = clamp(rect.y, MARGIN, VIEW_H - MARGIN - rect.h)
    end

    local function resize(delta)
        if delta == 0 then
            return
        end
        local centerX = rect.x + rect.w / 2
        local centerY = rect.y + rect.h / 2
        local w = clamp(rect.w + delta, MIN_W, MAX_W)
        local h = clamp(rect.h + delta, MIN_H, MAX_H)
        if w == rect.w and h == rect.h then
            return
        end
        rect.w, rect.h = w, h
        rect.x = math.floor(centerX - w / 2)
        rect.y = math.floor(centerY - h / 2)
        clampPanel()
    end

    local function wheelmoved(self, dy)
        if dy > 0 then
            resize(SIZE_STEP)
        elseif dy < 0 then
            resize(-SIZE_STEP)
        end
    end

    local function update(self, dt)
        if input.pressed("quit") then
            love.event.quit()
            return
        end

        local pointer = input.pointer()
        hoverCorner = cornerAt(pointer.x, pointer.y)
        if input.pressed("grab") then
            local corner = hoverCorner
            if corner then
                resizing = corner
                resizeAnchorX = (corner == "tl" or corner == "bl") and (rect.x + rect.w) or rect.x
                resizeAnchorY = (corner == "tl" or corner == "tr") and (rect.y + rect.h) or rect.y
            elseif pointInPanel(pointer.x, pointer.y) then
                dragging = true
                grabX = pointer.x - rect.x
                grabY = pointer.y - rect.y
            end
        end
        if not pointer.down then
            dragging = false
            resizing = nil
        end
        if resizing then
            local xdir = (resizing == "tr" or resizing == "br") and 1 or -1
            local ydir = (resizing == "bl" or resizing == "br") and 1 or -1
            local targetW = xdir > 0 and (pointer.x - resizeAnchorX) or (resizeAnchorX - pointer.x)
            local targetH = ydir > 0 and (pointer.y - resizeAnchorY) or (resizeAnchorY - pointer.y)
            local w = snapSize(targetW, MIN_W, MAX_W)
            local h = snapSize(targetH, MIN_H, MAX_H)
            rect.w, rect.h = w, h
            rect.x = xdir > 0 and resizeAnchorX or (resizeAnchorX - w)
            rect.y = ydir > 0 and resizeAnchorY or (resizeAnchorY - h)
            clampPanel()
        elseif dragging then
            rect.x = math.floor(pointer.x - grabX + 0.5)
            rect.y = math.floor(pointer.y - grabY + 0.5)
            clampPanel()
        end
    end

    local function draw(self, canvas)
        drawer:begin(canvas)
        drawer:add("main", 0, function()
            -- Subtle blueprint grid behind the parchment.
            love.graphics.setLineWidth(1)
            love.graphics.setColor(0.32, 0.42, 0.62, 0.10)
            for x = 0, VIEW_W, 32 do
                love.graphics.line(x + 0.5, 0, x + 0.5, VIEW_H)
            end
            for y = 0, VIEW_H, 32 do
                love.graphics.line(0, y + 0.5, VIEW_W, y + 0.5)
            end

            -- Soft drop shadow under the panel.
            love.graphics.setColor(0, 0, 0, 0.28)
            love.graphics.rectangle("fill", rect.x + 10, rect.y + 12, rect.w, rect.h, 14, 14)

            -- One shader-driven quad at 2x, with tiled borders and center.
            love.graphics.push()
            love.graphics.scale(PANEL_SCALE, PANEL_SCALE)
            love.graphics.setColor(1, 1, 1, 1)
            lovex.graphics.ninepatch(panel, rect.x / PANEL_SCALE, rect.y / PANEL_SCALE,
                rect.w / PANEL_SCALE, rect.h / PANEL_SCALE, {
                    source = SOURCE,
                    insets = INSETS,
                    mode = "tile",
                })
            love.graphics.pop()

            -- Text is drawn in screen coordinates so glyphs stay crisp.
            love.graphics.setFont(titleFont)
            love.graphics.setColor(0.29, 0.24, 0.17, 1)
            love.graphics.printf("Draggable Ninepatch", rect.x + 24,
                rect.y + rect.h / 2 - 42, rect.w - 48, "center")

            love.graphics.setFont(bodyFont)
            love.graphics.setColor(0.36, 0.30, 0.22, 1)
            love.graphics.printf("drag to move · drag handles to resize", rect.x + 24,
                rect.y + rect.h / 2 - 6, rect.w - 48, "center")

            love.graphics.setFont(smallFont)
            love.graphics.printf("lovex.graphics.ninepatch", rect.x + 24,
                rect.y + rect.h / 2 + 16, rect.w - 48, "center")

            -- Filled corner handles for resizing the panel.
            local handles = {
                { rect.x, rect.y, "tl" },
                { rect.x + rect.w, rect.y, "tr" },
                { rect.x, rect.y + rect.h, "bl" },
                { rect.x + rect.w, rect.y + rect.h, "br" },
            }
            for _, handle in ipairs(handles) do
                local active = resizing == handle[3] or hoverCorner == handle[3]
                love.graphics.setColor(0.29, 0.24, 0.17, 1)
                love.graphics.circle("fill", handle[1], handle[2], active and 12 or 10)
                love.graphics.setColor(1.0, active and 0.95 or 0.86, active and 0.70 or 0.48, 1)
                love.graphics.circle("fill", handle[1], handle[2], active and 8.5 or 7)
            end

            -- Screen labels and attribution.
            love.graphics.setFont(bodyFont)
            love.graphics.setColor(0.60, 0.67, 0.80, 0.90)
            love.graphics.print("lovex.graphics.ninepatch", 24, 22)

            love.graphics.setFont(smallFont)
            love.graphics.setColor(0.45, 0.50, 0.62, 0.85)
            love.graphics.printf("Art: Parchment GUI by zwonky · CC0 · OpenGameArt.org",
                0, VIEW_H - 30, VIEW_W, "center")
        end)
        drawer:finish()
    end

    local function updatePointer(self, input, manager)
        lovex.render.updatePointerTransform(input, manager, drawer)
    end

    return {
        update = update,
        draw = draw,
        updatePointer = updatePointer,
        wheelmoved = wheelmoved,
    }
end

local screen
local manager

function love.load()
    love.window.setMode(WINDOW_W, WINDOW_H, { resizable = true })
    love.window.setTitle("lovex.graphics.ninepatch demo")
    love.graphics.setBackgroundColor(0.03, 0.035, 0.05)

    input.bind("grab", "button", { "mouse:left" })
    input.bind("quit", "button", { "key:escape" })

    screen = Screen()
    manager = lovex.render.newScreenManager({
        canvas = {
            width = VIEW_W,
            height = VIEW_H,
            format = "normal",
            msaa = 0,
            filter = "nearest",
            wrap = "clamp",
        },
        clear = { 0, 0, 0, 1 },
        fit = {},
    })
    manager:switch(screen)
end

function love.update(dt)
    input.update(dt)
    manager:update(dt)
end

function love.draw()
    manager:draw()
    screen:updatePointer(input, manager)
end

function love.wheelmoved(dx, dy)
    if screen and screen.wheelmoved then
        screen:wheelmoved(dy)
    end
end
