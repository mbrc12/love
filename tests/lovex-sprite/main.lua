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

local function makeQuadrantTexture()
    local data = love.image.newImageData(4, 4)
    local colors = {
        {1, 0, 0}, -- top-left
        {0, 1, 0}, -- top-right
        {0, 0, 1}, -- bottom-left
        {1, 1, 1}, -- bottom-right
    }
    for y = 0, 3 do
        for x = 0, 3 do
            local col = x < 2 and 1 or 2
            local row = y < 2 and 1 or 2
            local c = colors[(row - 1) * 2 + col]
            data:setPixel(x, y, c[1], c[2], c[3], 1)
        end
    end
    local image = love.graphics.newImage(data)
    image:setFilter("nearest", "nearest")
    return image, colors
end

local function makeStripedTexture()
    local data = love.image.newImageData(8, 4)
    local colors = {
        {1, 0, 0},
        {0, 1, 0},
        {0, 0, 1},
        {1, 1, 0},
        {0, 1, 1},
        {1, 0, 1},
        {1, 0.5, 0},
        {0.5, 0.5, 0.5},
    }
    for x = 0, 7 do
        local c = colors[x + 1]
        for y = 0, 3 do
            data:setPixel(x, y, c[1], c[2], c[3], 1)
        end
    end
    local image = love.graphics.newImage(data)
    image:setFilter("nearest", "nearest")
    return image, colors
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

local function drawReference(canvas, texture, quad, settings, transformFn)
    local center = settings.center or Vec2(0.5, 0.5)
    local scale = settings.scale or 1
    local sx, sy
    if type(scale) == "number" then
        sx, sy = scale, scale
    else
        sx, sy = scale.x, scale.y
    end
    if settings.flipX then sx = -sx end
    if settings.flipY then sy = -sy end
    local ox = center.x * 4
    local oy = center.y * 4
    drawWithTransform(canvas, function()
        if transformFn then transformFn() end
        love.graphics.draw(texture, quad, settings.x or 0, settings.y or 0,
            settings.rotation or 0, sx, sy, ox, oy)
    end)
end

function love.load()
    assert(type(lovex.graphics.newSprite) == "function")
    assert(type(lovex.graphics.newClip) == "function")
    assert(lovex.sprite == nil and lovex.graphics.sprite == nil)
    assert(lovex.anim == nil and lovex.graphics.anim == nil)

    local texture, colors = makeQuadrantTexture()
    local striped, stripeColors = makeStripedTexture()

    local canvas = love.graphics.newCanvas(48, 48)
    canvas:setFilter("nearest", "nearest")
    local reference = love.graphics.newCanvas(48, 48)
    reference:setFilter("nearest", "nearest")

    -- Basic defaults, fields and read-only properties.
    local sprite = lovex.graphics.newSprite(texture)
    assert(sprite.texture == texture)
    local source = sprite.source
    assert(source.x == 0 and source.y == 0 and source.w == 4 and source.h == 4)
    source.x = 99
    assert(sprite.source.x == 0, "source copy is detached")
    assert(sprite.width == 4 and sprite.height == 4)
    local quad = sprite:getQuad()
    assert(quad ~= nil and type(quad) == "userdata")
    assert(sprite:getQuad() == quad, "getQuad returns cached quad")
    expectError(function() sprite.width = 8 end, "read-only")
    expectError(function() sprite.foo = 1 end, "read-only")

    -- Default relative centre is (0.5, 0.5).
    clearCanvas(canvas)
    drawWithTransform(canvas, function()
        sprite:draw({ x = 16, y = 16 })
    end)
    assert(colorNear(pixel(canvas, 14, 14), {1, 0, 0}), "default centre TL")
    assert(colorNear(pixel(canvas, 17, 14), {0, 1, 0}), "default centre TR")
    assert(colorNear(pixel(canvas, 14, 17), {0, 0, 1}), "default centre BL")
    assert(colorNear(pixel(canvas, 17, 17), {1, 1, 1}), "default centre BR")
    assert(pixel(canvas, 13, 13)[4] < 0.01)

    -- Source rectangle and relative feet pivot.
    local feet = lovex.graphics.newSprite(striped, { x = 4, y = 0, w = 4, h = 4 }, {
        x = 20, y = 20, center = Vec2(0.5, 1.0),
    })
    assert(feet.width == 4 and feet.height == 4)
    local fs = feet.source
    assert(fs.x == 4 and fs.y == 0 and fs.w == 4 and fs.h == 4)
    clearCanvas(canvas)
    drawWithTransform(canvas, function() feet:draw() end)
    -- Bottom-centre pivot at (20,20), frame spans x=18..21, y=16..19.
    assert(colorNear(pixel(canvas, 18, 16), stripeColors[5]), "feet top-left")
    assert(colorNear(pixel(canvas, 21, 19), stripeColors[8]), "feet bottom-right")
    assert(pixel(canvas, 18, 15)[4] < 0.01)

    -- Full texture source and default drawing at origin.
    local full = lovex.graphics.newSprite(texture)
    clearCanvas(canvas)
    drawWithTransform(canvas, function()
        full:draw({ center = Vec2(0, 0) })
    end)
    assert(colorNear(pixel(canvas, 0, 0), {1, 0, 0}))
    assert(colorNear(pixel(canvas, 3, 3), {1, 1, 1}))

    -- Sparse base settings are copied at creation; draw overrides merge per field.
    local merged = lovex.graphics.newSprite(texture, nil, {
        x = 16, y = 16,
        center = Vec2(0.5, 1.0),
        scale = 2,
    })
    clearCanvas(canvas)
    drawWithTransform(canvas, function()
        merged:draw({ flipX = true })
    end)
    -- Scaled 2x, flipped around bottom-centre: spans x=12..19, y=8..15.
    assert(colorNear(pixel(canvas, 12, 8), {0, 1, 0}), "flipped top-right becomes top-left")
    assert(colorNear(pixel(canvas, 16, 8), {1, 0, 0}), "flipped default scale/centre")
    assert(colorNear(pixel(canvas, 12, 12), {1, 1, 1}), "flipped bottom-right becomes bottom-left")
    assert(colorNear(pixel(canvas, 16, 12), {0, 0, 1}), "flipped bottom-left becomes bottom-right")

    -- Mutating the creation table after creation does not affect the sprite.
    local mutable = { center = Vec2(0, 0), scale = 1 }
    local stable = lovex.graphics.newSprite(texture, nil, mutable)
    mutable.center = Vec2(1, 1)
    mutable.scale = 4
    clearCanvas(canvas)
    drawWithTransform(canvas, function()
        stable:draw({ x = 10, y = 10 })
    end)
    assert(colorNear(pixel(canvas, 10, 10), {1, 0, 0}), "creation settings copied")

    -- Scale, rotation, flips and active love.graphics transforms match love.graphics.draw.
    local testCases = {
        {
            settings = { x = 20, y = 18, center = Vec2(0.5, 1.0), scale = 1.5 },
            transform = function() love.graphics.translate(4, 3) end,
        },
        {
            settings = { x = 24, y = 22, center = Vec2(0.25, 0.75), rotation = 0.45,
                scale = Vec2(1.5, 0.75), flipX = true },
            transform = function()
                love.graphics.translate(3, 5)
                love.graphics.rotate(-0.2)
                love.graphics.scale(1.1, 0.9)
            end,
        },
        {
            settings = { x = 26, y = 24, center = Vec2(0, 0), rotation = -0.6,
                scale = 1.25, flipY = true },
            transform = function()
                love.graphics.applyTransform(love.math.newTransform(4, 2, 0.3, 1.2, 0.8))
            end,
        },
        {
            settings = { x = 22, y = 20, center = Vec2(0.5, 0.5), scale = Vec2(-1.5, 1.25) },
            transform = function()
                love.graphics.translate(2, 6)
                love.graphics.shear(0.1, 0.05)
            end,
        },
    }
    local refQuad = love.graphics.newQuad(0, 0, 4, 4, texture)
    for i, case in ipairs(testCases) do
        drawWithTransform(canvas, function()
            if case.transform then case.transform() end
            sprite:draw(case.settings)
        end)
        drawReference(reference, texture, refQuad, case.settings, case.transform)
        local ok, detail = canvasesNear(canvas, reference)
        assert(ok, ("sprite transform case %d mismatch: %s"):format(i, detail or "?"))
    end

    -- Active transform composition is visible even without sprite overrides.
    local shifted = lovex.graphics.newSprite(texture, nil, { x = 10, y = 10, center = Vec2(0, 0) })
    clearCanvas(canvas)
    drawWithTransform(canvas, function()
        love.graphics.translate(5, 7)
        shifted:draw()
    end)
    assert(colorNear(pixel(canvas, 15, 17), {1, 0, 0}), "active translate moves the sprite")
    assert(pixel(canvas, 10, 10)[4] < 0.01, "sprite does not draw at untransformed origin")

    -- Stored transform is not changed by active transform or draw overrides.
    local flipOverride = { x = 12, y = 12, flipX = true }
    clearCanvas(canvas)
    drawWithTransform(canvas, function() shifted:draw(flipOverride) end)
    flipOverride.x = 30
    clearCanvas(canvas)
    drawWithTransform(canvas, function() shifted:draw(flipOverride) end)
    assert(colorNear(pixel(canvas, 29, 12), {1, 0, 0}), "override table is read at draw time")

    -- Validation.
    expectError(function() lovex.graphics.newSprite() end, "texture must be a love.graphics.Texture")
    expectError(function() lovex.graphics.newSprite("nope") end, "texture must be a love.graphics.Texture")
    expectError(function() lovex.graphics.newSprite(texture, 5) end, "source must be a table")
    expectError(function() lovex.graphics.newSprite(texture, { bogus = 1 }) end, "unknown lovex.graphics.newSprite source field")
    expectError(function() lovex.graphics.newSprite(texture, { x = 1.5 }) end, "must be an integer")
    expectError(function() lovex.graphics.newSprite(texture, { x = -1 }) end, "non-negative")
    expectError(function() lovex.graphics.newSprite(texture, { x = 0, y = 0, w = 0 }) end, "positive")
    expectError(function() lovex.graphics.newSprite(texture, { x = 2, y = 0, w = 4 }) end, "inside texture bounds")
    expectError(function() lovex.graphics.newSprite(texture, nil, 5) end, "settings must be a table")
    expectError(function() lovex.graphics.newSprite(texture, nil, { bogus = 1 }) end, "unknown lovex.graphics.newSprite settings field")
    expectError(function() lovex.graphics.newSprite(texture, nil, { x = "no" }) end, "x must be a finite number")
    expectError(function() lovex.graphics.newSprite(texture, nil, { x = 0 / 0 }) end, "x must be a finite number")
    expectError(function() lovex.graphics.newSprite(texture, nil, { center = { x = 0.5, y = 0.5 } }) end, "center must be a lovex.math.Vec2")
    expectError(function() lovex.graphics.newSprite(texture, nil, { center = Vec2(0 / 0, 0.5) }) end, "finite numbers")
    expectError(function() lovex.graphics.newSprite(texture, nil, { rotation = 1 / 0 }) end, "rotation must be a finite number")
    expectError(function() lovex.graphics.newSprite(texture, nil, { scale = "big" }) end, "scale must be a finite number or lovex.math.Vec2")
    expectError(function() lovex.graphics.newSprite(texture, nil, { scale = Vec2(1 / 0, 1) }) end, "finite numbers")
    expectError(function() lovex.graphics.newSprite(texture, nil, { flipX = 1 }) end, "flipX must be a boolean")
    expectError(function() sprite:draw(5) end, "settings must be a table")
    expectError(function() sprite:draw({ bogus = 1 }) end, "unknown lovex.graphics.Sprite:draw settings field")
    expectError(function() sprite:draw({ center = "x" }) end, "center must be a lovex.math.Vec2")
    expectError(function() sprite:draw({ scale = 0 / 0 }) end, "scale must be a finite number or lovex.math.Vec2")

    print("LOVEX_SPRITE_TEST_OK")
    love.event.quit()
end
