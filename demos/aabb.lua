-- Small interactive demo for lovex.aabb.World and its debugDraw.
-- Run with: ./build/love love/demos/aabb.lua

local Vec2 = lovex.math.Vec2
local aabb = lovex.aabb
local input = lovex.input

local VIEW_W, VIEW_H = 640, 480
local WINDOW_W, WINDOW_H = 960, 540
local W, H = VIEW_W, VIEW_H
local WALL, BOX = 1, 2
local MOVE_SPEED = 260
local PLAYER_W, PLAYER_H = 14, 20
local COLS, ROWS = 8, 5

local COLORS = {
    grid = {0.35, 0.75, 1.0, 0.16},
    enabled = {0.30, 0.95, 0.50, 1.0},
    disabled = {0.55, 0.58, 0.65, 0.65},
    large = {1.0, 0.68, 0.18, 1.0},
    largeDisabled = {0.55, 0.36, 0.14, 0.65},
}

local function Screen()
    local viewport = lovex.viewport.new(VIEW_W, VIEW_H, { cameraMode = "topleft" })
    viewport:getCanvas():setFilter("nearest", "nearest")
    viewport:getCamera():setPosition(0, 0)

    local gui = lovex.gui.simple.new({ theme = "dark", fontSize = 12 })

    local effects = lovex.post.effects
    local glow = effects.glow({ minLuma = 0.55, strength = 1.5 })
    local chroma = effects.chromaSep({ angle = 0, radius = 1.0 })
    local scanlines = effects.scanlines({
        width = 2,
        phase = 0,
        thickness = 0.8,
        opacity = 0.25,
        color = { 0, 0, 0 },
    })
    local phosphor = effects.phosphor({ strength = 0.15 })
    local grain = effects.filmGrain({ strength = 0.05, size = 1, seed = 0 })
    local postfx = {
        enabled = true,
        chain = lovex.post.newChain({
            effects = { glow, chroma, scanlines, phosphor, grain },
            filter = "nearest",
            clear = { 0, 0, 0, 1 },
        }),
        effects = { glow, chroma, scanlines, phosphor, grain },
        glow = glow,
        chroma = chroma,
        scanlines = scanlines,
        phosphor = phosphor,
        grain = grain,
    }
    
    ---@type lovex.aabb.World
    local world
    local walls
    local boxes
    local player
    local selected
    local drag

    local function addBox(name, x, y, w, h, enabled)
        local body = world:newBody(aabb.AABB(x, y, w, h), {
            layer = BOX,
            mask = WALL | BOX,
            enabled = enabled ~= false,
        })
        body.userdata = name
        boxes[#boxes + 1] = body
        return body
    end

    local function reset()
        world = aabb.newWorld("bvh")
        walls = {}
        boxes = {}
        selected = nil
        drag = nil

        -- Body userdata owns the C++ body through Lua; keep wall handles referenced.
        local wall = { layer = WALL, mask = BOX }
        walls[#walls + 1] = world:newBody(aabb.AABB(0, 0, W, 16), wall)
        walls[#walls + 1] = world:newBody(aabb.AABB(0, H - 16, W, 16), wall)
        walls[#walls + 1] = world:newBody(aabb.AABB(0, 0, 16, H), wall)
        walls[#walls + 1] = world:newBody(aabb.AABB(W - 16, 0, 16, H), wall)

        for row = 1, ROWS do
            for col = 1, COLS do
                local x = 96 + (col - 1) * 66
                local y = 96 + (row - 1) * 56
                local w = 24 + ((col * 17 + row * 11) % 30)
                local h = 20 + ((col * 7 + row * 13) % 30)
                local enabled = (row * COLS + col) % 7 ~= 0
                addBox(("box %d,%d"):format(row, col), x, y, w, h, enabled)
            end
        end

        addBox("large", 24, 382, 592, 74)
        player = addBox("player", 48, H / 2 - PLAYER_H / 2, PLAYER_W, PLAYER_H)
        selected = player
    end

    local function boxAt(x, y)
        for i = #boxes, 1, -1 do
            local body = boxes[i]
            if aabb.containsPoint(body:getBox(), Vec2(x, y)) then
                return body
            end
        end
    end

    reset()

    local drawer = lovex.render.newDraw({
        {
            name = "main",
            viewport = viewport,
            clear = { 0.07, 0.08, 0.11, 1 },
            pointer = true,
            postprocess = postfx.chain,
        },
    })

    local function updateForm()
        local simple = lovex.gui.simple
        local form = {
            "drag: mouse · move: WASD/arrows",
            "Space: disable · R: reset · Esc: quit",
            simple.separator(),
            { "Selected", selected and selected.userdata or "none" },
        }
        local values = {}

        if selected then
            local box = selected:getBox()
            values.enabled = selected:isEnabled()
            values.x, values.y, values.width, values.height = box.x, box.y, box.w, box.h
            form[#form + 1] = { "Enabled", "checkbox", "enabled" }
            form[#form + 1] = { "X", { "drag", min = 0, max = W, speed = 1, format = "%.0f" }, "x" }
            form[#form + 1] = { "Y", { "drag", min = 0, max = H, speed = 1, format = "%.0f" }, "y" }
            form[#form + 1] = { "Width", { "drag", min = 4, max = W, speed = 1, format = "%.0f" }, "width" }
            form[#form + 1] = { "Height", { "drag", min = 4, max = H, speed = 1, format = "%.0f" }, "height" }
        end

        form[#form + 1] = simple.separator()
        form[#form + 1] = { "Postprocess", "checkbox", "postEnabled" }
        values.postEnabled = postfx.enabled
        if postfx.enabled then
            values.postGlow = postfx.glow.strength
            values.postChroma = postfx.chroma.radius
            values.postScanlines = postfx.scanlines.opacity
            values.postPhosphor = postfx.phosphor.strength
            values.postGrain = postfx.grain.strength
            form[#form + 1] = { "Glow strength", { "slider", min = 0, max = 4 }, "postGlow" }
            form[#form + 1] = { "Chroma radius", { "slider", min = 0, max = 4 }, "postChroma" }
            form[#form + 1] = { "Scanline opacity", { "slider", min = 0, max = 1 }, "postScanlines" }
            form[#form + 1] = { "Phosphor strength", { "slider", min = 0, max = 1 }, "postPhosphor" }
            form[#form + 1] = { "Film grain", { "slider", min = 0, max = 0.3 }, "postGrain" }
        end

        form[#form + 1] = simple.separator()
        form[#form + 1] = ("bodies: %d  |  %d fps"):format(world:getBodyCount(), love.timer.getFPS())
        form[#form + 1] = "yellow: player · grey: disabled bodies"
        form[#form + 1] = "640x480 letterboxed"

        values = gui:form(form, {
            id = "aabb",
            title = "AABB debug",
            x = 24,
            y = 24,
            width = 380,
            values = values,
        })

        if selected then
            if values.enabled ~= selected:isEnabled() then
                selected:setEnabled(values.enabled)
            end
            local box = selected:getBox()
            local x, y, w, h = values.x, values.y, values.width, values.height
            w = math.max(4, math.min(W, w))
            h = math.max(4, math.min(H, h))
            x = math.max(0, math.min(W - w, x))
            y = math.max(0, math.min(H - h, y))
            if x ~= box.x or y ~= box.y or w ~= box.w or h ~= box.h then
                selected:setBox(aabb.AABB(x, y, w, h))
            end
        end

        if values.postEnabled ~= postfx.enabled then
            postfx.enabled = values.postEnabled
            for _, effect in ipairs(postfx.effects) do
                effect.enabled = postfx.enabled
            end
        end
        if postfx.enabled then
            postfx.glow.strength = values.postGlow
            postfx.chroma.radius = values.postChroma
            postfx.scanlines.opacity = values.postScanlines
            postfx.phosphor.strength = values.postPhosphor
            postfx.grain.strength = values.postGrain
        end
    end

    local function moveBody(body, displacement, slide)
        local remaining = displacement
        local iterations = slide and 8 or 1
        for _ = 1, iterations do
            if remaining.x == 0 and remaining.y == 0 then
                return
            end
            local hits = body:query(remaining)
            local minTime = math.huge
            for _, hit in ipairs(hits) do
                local normal = hit.normal
                if normal and (normal.x * remaining.x + normal.y * remaining.y) < 0 then
                    minTime = math.min(minTime, hit.time)
                end
            end
            if minTime == math.huge then
                body:setPosition(body:getPosition() + remaining)
                return
            end
            if minTime > 0 then
                body:setPosition(body:getPosition() + remaining * minTime)
            end
            if not slide then
                return
            end
            local left = remaining * (1 - minTime)
            for _, hit in ipairs(hits) do
                local normal = hit.normal
                if normal and hit.time <= minTime + 1e-9 then
                    local into = normal.x * left.x + normal.y * left.y
                    if into < 0 then
                        left = left - normal * into
                    end
                end
            end
            remaining = left
        end
    end

    local function updateGame(dt)
        if input.pressed("quit") then
            love.event.quit()
            return
        end
        if input.pressed("reset") then
            reset()
        end
        if input.pressed("toggle") and selected then
            selected:setEnabled(not selected:isEnabled())
        end

        local pointer = input.pointer()
        if input.pressed("grab") then
            selected = boxAt(pointer.x, pointer.y)
            drag = pointer.down and selected or nil
        elseif not pointer.down then
            drag = nil
        end
        if drag and (pointer.dx ~= 0 or pointer.dy ~= 0) then
            moveBody(drag, Vec2(pointer.dx, pointer.dy), false)
        end

        if selected then
            local move = input.value("move")
            if move.x ~= 0 or move.y ~= 0 then
                moveBody(selected, move * (MOVE_SPEED * dt), true)
            end
        end

        updateForm()
    end

    local function update(self, dt)
        if postfx.enabled then
            postfx.grain.seed = love.math.random() * 1000
        end
        updateGame(dt)
    end

    local function draw(self, canvas)
        drawer:begin(canvas)
        drawer:add("main", 0, function()
            world:debugDraw()
            if player then
                local box = player:getBox()
                love.graphics.setColor(1.0, 0.9, 0.35, 0.95)
                love.graphics.rectangle("line", box.x - 2, box.y - 2, box.w + 4, box.h + 4, 2, 2)
            end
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
    }
end

local screen
local manager

function love.load()
    love.window.setMode(WINDOW_W, WINDOW_H, { resizable = true })
    love.window.setTitle("lovex.aabb demo - 640x480 letterboxed")
    love.graphics.setBackgroundColor(0, 0, 0)

    input.bind("move", "vector2", {
        { keys = { up = "scan:w", down = "scan:s", left = "scan:a", right = "scan:d" } },
        { keys = { up = "scan:up", down = "scan:down", left = "scan:left", right = "scan:right" } },
    })
    input.bind("grab", "button", { "mouse:left" })
    input.bind("toggle", "button", { "scan:space" })
    input.bind("reset", "button", { "key:r" })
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
    lovex.gui.update(dt)
    input.update(dt)
    manager:update(dt)
end

function love.draw()
    manager:draw()
    screen:updatePointer(input, manager)
    lovex.gui.render()
end
