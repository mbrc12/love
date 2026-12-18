local Vec2 = lovex.math.Vec2

local function near(a, b, eps)
    return math.abs(a - b) <= (eps or 1e-4)
end

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error")
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

local FRAME_COLORS = {
    {1, 0, 0}, -- 1: top-left
    {0, 1, 0}, -- 2: top-center
    {0, 0, 1}, -- 3: top-right
    {1, 1, 0}, -- 4: bottom-left
    {0, 1, 1}, -- 5: bottom-center
    {1, 0, 1}, -- 6: bottom-right
}

local function makeSheet()
    local data = love.image.newImageData(12, 8)
    for y = 0, 7 do
        for x = 0, 11 do
            local col = math.floor(x / 4)
            local row = math.floor(y / 4)
            local c = FRAME_COLORS[row * 3 + col + 1]
            data:setPixel(x, y, c[1], c[2], c[3], 1)
        end
    end
    local image = love.graphics.newImage(data)
    image:setFilter("nearest", "nearest")
    return image
end

local function clearCanvas(canvas)
    love.graphics.push("all")
    love.graphics.setCanvas(canvas)
    love.graphics.clear(0, 0, 0, 0)
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.setShader()
    love.graphics.setBlendMode("alpha")
    love.graphics.setScissor()
    love.graphics.origin()
    love.graphics.pop()
end

local function drawWithTransform(canvas, fn)
    love.graphics.push("all")
    love.graphics.setCanvas(canvas)
    love.graphics.clear(0, 0, 0, 0)
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.setShader()
    love.graphics.setBlendMode("alpha")
    love.graphics.setScissor()
    love.graphics.origin()
    fn()
    love.graphics.pop()
end

local function pixel(canvas, x, y)
    local data = love.graphics.readbackTexture(canvas)
    return { data:getPixel(x, y) }
end

local function colorNear(px, c, eps)
    eps = eps or 0.03
    return near(px[1], c[1], eps) and near(px[2], c[2], eps) and near(px[3], c[3], eps) and near(px[4], c[4] or 1, eps)
end

local function canvasesNear(a, b, eps)
    eps = eps or 0.04
    local da = love.graphics.readbackTexture(a)
    local db = love.graphics.readbackTexture(b)
    for y = 0, da:getHeight() - 1 do
        for x = 0, da:getWidth() - 1 do
            local ar, ag, ab, aa = da:getPixel(x, y)
            local br, bg, bb, ba = db:getPixel(x, y)
            if not (near(ar, br, eps) and near(ag, bg, eps) and near(ab, bb, eps) and near(aa, ba, eps)) then
                return false, ("pixel %d,%d: (%s,%s,%s,%s) vs (%s,%s,%s,%s)"):format(
                    x, y, ar, ag, ab, aa, br, bg, bb, ba)
            end
        end
    end
    return true
end

function love.load()
    local sheet = makeSheet()
    local canvas = love.graphics.newCanvas(48, 48)
    canvas:setFilter("nearest", "nearest")
    local reference = love.graphics.newCanvas(48, 48)
    reference:setFilter("nearest", "nearest")

    local base = { x = 10, y = 10, center = Vec2(0, 0) }
    local spec = {
        texture = sheet,
        source = { x = 0, y = 0, w = 4, h = 4 },
        nx = 3,
        ny = 2,
        duration = 0.5,
    }

    local clip = lovex.graphics.newClip(spec, base)
    assert(near(clip:totalTime(), 3.0), "default seq total time")
    expectError(function() clip.foo = 1 end, "read-only")

    local function drawAt(clipObj, t, settings)
        drawWithTransform(canvas, function()
            clipObj:draw(t, settings)
        end)
        return pixel(canvas, 10, 10)
    end

    -- Default seq is row-major 1..nx*ny; times select frames and hold the last frame.
    assert(colorNear(drawAt(clip, 0), FRAME_COLORS[1]), "t=0 frame 1")
    assert(colorNear(drawAt(clip, 0.49), FRAME_COLORS[1]), "t=0.49 frame 1")
    assert(colorNear(drawAt(clip, 0.5), FRAME_COLORS[2]), "t=0.5 frame 2")
    assert(colorNear(drawAt(clip, 1.0), FRAME_COLORS[3]), "t=1.0 frame 3")
    assert(colorNear(drawAt(clip, 1.5), FRAME_COLORS[4]), "t=1.5 frame 4")
    assert(colorNear(drawAt(clip, 2.0), FRAME_COLORS[5]), "t=2.0 frame 5")
    assert(colorNear(drawAt(clip, 2.5), FRAME_COLORS[6]), "t=2.5 frame 6")
    assert(colorNear(drawAt(clip, 3.0), FRAME_COLORS[6]), "non-loop holds last frame at totalTime")
    assert(colorNear(drawAt(clip, 100.0), FRAME_COLORS[6]), "non-loop holds last frame past totalTime")

    -- Loop wraps time modulo totalTime.
    local loopSpec = {
        texture = sheet,
        source = { x = 0, y = 0, w = 4, h = 4 },
        nx = 3,
        ny = 2,
        duration = 0.5,
        loop = true,
    }
    local looping = lovex.graphics.newClip(loopSpec, base)
    assert(near(looping:totalTime(), 3.0))
    assert(colorNear(drawAt(looping, 3.0), FRAME_COLORS[1]), "loop wraps at totalTime")
    assert(colorNear(drawAt(looping, 3.5), FRAME_COLORS[2]), "loop wraps to frame 2")
    assert(colorNear(drawAt(looping, 6.0), FRAME_COLORS[1]), "loop wraps twice")
    assert(colorNear(drawAt(looping, 1.75), FRAME_COLORS[4]), "loop frame 4")

    -- Sequence controls playback order and clip length.
    local pingpongSpec = {
        texture = sheet,
        source = { x = 0, y = 0, w = 4, h = 4 },
        nx = 3,
        ny = 2,
        seq = { 1, 2, 3, 4, 3, 2 },
        duration = 0.5,
    }
    local pingpong = lovex.graphics.newClip(pingpongSpec, base)
    assert(near(pingpong:totalTime(), 3.0), "seq length sets totalTime")
    assert(colorNear(drawAt(pingpong, 0), FRAME_COLORS[1]))
    assert(colorNear(drawAt(pingpong, 0.5), FRAME_COLORS[2]))
    assert(colorNear(drawAt(pingpong, 1.0), FRAME_COLORS[3]))
    assert(colorNear(drawAt(pingpong, 1.5), FRAME_COLORS[4]))
    assert(colorNear(drawAt(pingpong, 2.0), FRAME_COLORS[3]))
    assert(colorNear(drawAt(pingpong, 2.5), FRAME_COLORS[2]))
    assert(colorNear(drawAt(pingpong, 3.0), FRAME_COLORS[2]), "non-loop holds last seq entry")
    assert(colorNear(drawAt(pingpong, 99), FRAME_COLORS[2]))

    local repeatedSpec = {
        texture = sheet,
        source = { x = 0, y = 0, w = 4, h = 4 },
        nx = 3,
        ny = 2,
        seq = { 6, 6, 1 },
        duration = 0.25,
    }
    local repeated = lovex.graphics.newClip(repeatedSpec, base)
    assert(near(repeated:totalTime(), 0.75))
    assert(colorNear(drawAt(repeated, 0), FRAME_COLORS[6]))
    assert(colorNear(drawAt(repeated, 0.24), FRAME_COLORS[6]))
    assert(colorNear(drawAt(repeated, 0.5), FRAME_COLORS[1]))

    -- Source offset starts the grid inside a texture.
    local offset = lovex.graphics.newClip({
        texture = sheet,
        source = { x = 4, y = 4, w = 4, h = 4 },
        nx = 2,
        ny = 1,
        duration = 0.5,
    }, base)
    assert(colorNear(drawAt(offset, 0), FRAME_COLORS[5]))
    assert(colorNear(drawAt(offset, 0.5), FRAME_COLORS[6]))

    -- Sparse defaults + draw overrides + active love.graphics transforms match love.graphics.draw.
    local transformBase = {
        x = 24, y = 24,
        center = Vec2(0.5, 1.0),
        scale = 2,
        rotation = 0.15,
    }
    local transformed = lovex.graphics.newClip({
        texture = sheet,
        source = { x = 0, y = 0, w = 4, h = 4 },
        nx = 3,
        ny = 2,
        seq = { 4 },
        duration = 1.0,
    }, transformBase)

    local override = { x = 20, y = 22, rotation = 0.4, flipX = true, scale = Vec2(1.5, 0.75) }
    local function activeTransform()
        love.graphics.translate(5, 4)
        love.graphics.rotate(-0.2)
        love.graphics.scale(1.1, 0.9)
        love.graphics.shear(0.05, 0.02)
    end

    drawWithTransform(canvas, function()
        activeTransform()
        transformed:draw(0.25, override)
    end)

    local refQuad = love.graphics.newQuad(0, 4, 4, 4, sheet)
    drawWithTransform(reference, function()
        activeTransform()
        local sx = override.scale.x * (override.flipX and -1 or 1)
        local sy = override.scale.y
        local ox = override.center and override.center.x * 4 or transformBase.center.x * 4
        local oy = override.center and override.center.y * 4 or transformBase.center.y * 4
        love.graphics.draw(sheet, refQuad, override.x, override.y, override.rotation, sx, sy, ox, oy)
    end)
    local ok, detail = canvasesNear(canvas, reference)
    assert(ok, "clip transform composition mismatch: " .. tostring(detail))

    -- Draw override only replaces supplied fields; base centre and y survive an x override.
    local simpleBase = { x = 10, y = 10, center = Vec2(0, 0) }
    local simple = lovex.graphics.newClip({
        texture = sheet,
        source = { x = 0, y = 0, w = 4, h = 4 },
        nx = 3,
        ny = 2,
        duration = 0.5,
    }, simpleBase)
    clearCanvas(canvas)
    drawWithTransform(canvas, function()
        simple:draw(0, { x = 20 })
    end)
    assert(colorNear(pixel(canvas, 20, 10), FRAME_COLORS[1]), "override x keeps base y/centre")
    assert(pixel(canvas, 10, 10)[4] < 0.01, "base x is overridden")

    -- Validation: spec and fields.
    expectError(function() lovex.graphics.newClip() end, "spec must be a table")
    expectError(function() lovex.graphics.newClip(5) end, "spec must be a table")
    expectError(function() lovex.graphics.newClip({}) end, "texture must be a love.graphics.Texture")
    expectError(function() lovex.graphics.newClip({ texture = "nope" }) end, "texture must be a love.graphics.Texture")
    expectError(function() lovex.graphics.newClip({ texture = sheet, nx = 3, ny = 2, duration = 0.5, source = { x = 0, y = 0, w = 4, h = 4 }, bogus = 1 }) end, "unknown lovex.graphics.newClip spec field")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, ny = 2, duration = 0.5 }) end, "nx must be a positive integer")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 0, ny = 2, duration = 0.5 }) end, "nx must be a positive integer")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 1.5, duration = 0.5 }) end, "ny must be a positive integer")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2 }) end, "duration must be a positive finite number")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0 }) end, "duration must be a positive finite number")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 1 / 0 }) end, "duration must be a positive finite number")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5, loop = 1 }) end, "loop must be a boolean")
    expectError(function() lovex.graphics.newClip({ texture = sheet, nx = 3, ny = 2, duration = 0.5 }) end, "source must be a table")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = 5, nx = 3, ny = 2, duration = 0.5 }) end, "source must be a table")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0 }, nx = 3, ny = 2, duration = 0.5 }) end, "source w and h are required")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 0, h = 4 }, nx = 3, ny = 2, duration = 0.5 }) end, "positive integers")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = -1, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5 }) end, "non-negative")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4, bogus = 1 }, nx = 3, ny = 2, duration = 0.5 }) end, "unknown lovex.graphics.newClip source field")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 4, ny = 2, duration = 0.5 }) end, "frame grid must lie inside texture bounds")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 3, duration = 0.5 }) end, "frame grid must lie inside texture bounds")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5, seq = {} }) end, "non-empty 1-based integer array")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5, seq = { 1, 2, nil, 3 } }) end, "1-based integer array")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5, seq = { 1, 2, "3" } }) end, "seq values must be integers")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5, seq = { 1, 2, 7 } }) end, "seq values must be integers in 1..6")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5, seq = { 1, 0 } }) end, "seq values must be integers in 1..6")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5, seq = { 1, foo = 2 } }) end, "1-based integer array")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5 }, 5) end, "settings must be a table")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5 }, { bogus = 1 }) end, "unknown lovex.graphics.newClip settings field")
    expectError(function() lovex.graphics.newClip({ texture = sheet, source = { x = 0, y = 0, w = 4, h = 4 }, nx = 3, ny = 2, duration = 0.5 }, { center = { x = 1, y = 1 } }) end, "center must be a lovex.math.Vec2")

    -- Validation: clip draw time and overrides.
    expectError(function() clip:draw() end, "t must be a non-negative finite number")
    expectError(function() clip:draw("0") end, "t must be a non-negative finite number")
    expectError(function() clip:draw(-0.1) end, "t must be a non-negative finite number")
    expectError(function() clip:draw(0 / 0) end, "t must be a non-negative finite number")
    expectError(function() clip:draw(1 / 0) end, "t must be a non-negative finite number")
    expectError(function() clip:draw(0, 5) end, "settings must be a table")
    expectError(function() clip:draw(0, { bogus = 1 }) end, "unknown lovex.graphics.Clip:draw settings field")
    expectError(function() clip:draw(0, { center = 1 }) end, "center must be a lovex.math.Vec2")
    expectError(function() clip:draw(0, { scale = "x" }) end, "scale must be a finite number or lovex.math.Vec2")

    print("LOVEX_ANIM_TEST_OK")
    love.event.quit()
end
