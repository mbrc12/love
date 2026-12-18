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

local function pixel(canvas, x, y)
    local data = love.graphics.readbackTexture(canvas)
    return { data:getPixel(x, y) }
end

local function colorNear(px, r, g, b, eps)
    eps = eps or 0.03
    return near(px[1], r, eps) and near(px[2], g, eps) and near(px[3], b, eps)
end

local function drawOn(canvas, fn)
    love.graphics.push("all")
    love.graphics.setCanvas(canvas)
    love.graphics.clear(0, 0, 0, 0)
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.setBlendMode("alpha")
    love.graphics.setShader()
    love.graphics.setScissor()
    fn()
    love.graphics.pop()
end

local function makeRegionTexture()
    local colors = {
        {1, 0, 0},     -- top-left
        {0, 1, 0},     -- top
        {0, 0, 1},     -- top-right
        {1, 1, 0},     -- left
        {1, 0, 1},     -- center
        {0, 1, 1},     -- right
        {1, 0.5, 0},   -- bottom-left
        {0.5, 0, 1},   -- bottom
        {0.5, 0.5, 0.5} -- bottom-right
    }
    local data = love.image.newImageData(12, 12)
    for y = 0, 11 do
        for x = 0, 11 do
            local col = x < 4 and 1 or (x < 8 and 2 or 3)
            local row = y < 4 and 1 or (y < 8 and 2 or 3)
            local c = colors[(row - 1) * 3 + col]
            data:setPixel(x, y, c[1], c[2], c[3], 1)
        end
    end
    local image = love.graphics.newImage(data)
    image:setFilter("nearest", "nearest")
    return image, colors
end

local function fillTilePattern(data, ox, oy)
    local border = {0.2, 0.2, 0.2}
    local cols = {
        {1, 0, 0},
        {0, 1, 0},
        {0, 0, 1},
        {1, 1, 0}
    }
    for y = 0, 7 do
        for x = 0, 7 do
            if x < 2 or x >= 6 or y < 2 or y >= 6 then
                data:setPixel(ox + x, oy + y, border[1], border[2], border[3], 1)
            else
                local c = cols[(x - 2) + 1]
                data:setPixel(ox + x, oy + y, c[1], c[2], c[3], 1)
            end
        end
    end
end

local function makeTileTexture()
    local data = love.image.newImageData(8, 8)
    fillTilePattern(data, 0, 0)
    local image = love.graphics.newImage(data)
    image:setFilter("nearest", "nearest")
    return image
end

function love.load()
    assert(type(lovex.graphics) == "table")
    assert(type(lovex.graphics.ninepatch) == "function")

    local panel, region = makeRegionTexture()
    local tileTex = makeTileTexture()

    local canvas = love.graphics.newCanvas(32, 32)
    canvas:setFilter("nearest", "nearest")

    -- Stretch mode with 4-pixel source insets: corners stay 4x4, edges and center stretch.
    drawOn(canvas, function()
        lovex.graphics.ninepatch(panel, 2, 2, 20, 20, {
            insets = { left = 4, top = 4, right = 4, bottom = 4 },
        })
    end)

    local function at(x, y)
        return pixel(canvas, x, y)
    end
    assert(colorNear(at(2, 2), region[1][1], region[1][2], region[1][3]), "top-left corner")
    assert(colorNear(at(5, 5), region[1][1], region[1][2], region[1][3]), "top-left corner extent")
    assert(colorNear(at(6, 2), region[2][1], region[2][2], region[2][3]), "top edge")
    assert(colorNear(at(17, 2), region[2][1], region[2][2], region[2][3]), "top edge extent")
    assert(colorNear(at(18, 2), region[3][1], region[3][2], region[3][3]), "top-right corner")
    assert(colorNear(at(2, 6), region[4][1], region[4][2], region[4][3]), "left edge")
    assert(colorNear(at(6, 6), region[5][1], region[5][2], region[5][3]), "center")
    assert(colorNear(at(17, 17), region[5][1], region[5][2], region[5][3]), "center extent")
    assert(colorNear(at(18, 6), region[6][1], region[6][2], region[6][3]), "right edge")
    assert(colorNear(at(2, 18), region[7][1], region[7][2], region[7][3]), "bottom-left corner")
    assert(colorNear(at(6, 21), region[8][1], region[8][2], region[8][3]), "bottom edge")
    assert(colorNear(at(21, 21), region[9][1], region[9][2], region[9][3]), "bottom-right corner")
    assert(at(1, 1)[4] < 0.01 and at(22, 22)[4] < 0.01, "outside destination is untouched")
    assert(at(2, 2)[4] > 0.99, "inside destination is opaque")

    -- Uniform numeric insets shorthand.
    drawOn(canvas, function()
        lovex.graphics.ninepatch(panel, 0, 0, 12, 12, { insets = 4 })
    end)
    assert(colorNear(at(0, 0), region[1][1], region[1][2], region[1][3]))
    assert(colorNear(at(11, 11), region[9][1], region[9][2], region[9][3]))

    -- Tile mode repeats the source center at 1:1, unlike stretch mode.
    local tileCanvas = love.graphics.newCanvas(16, 16)
    tileCanvas:setFilter("nearest", "nearest")
    drawOn(tileCanvas, function()
        lovex.graphics.ninepatch(tileTex, 0, 0, 12, 12, {
            insets = 2,
            mode = "tile",
        })
    end)
    local expectedTile = { {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0} }
    for i, c in ipairs(expectedTile) do
        local px = pixel(tileCanvas, 2 + i - 1, 6)
        assert(colorNear(px, c[1], c[2], c[3]), "tile center column " .. i)
    end
    assert(colorNear(pixel(tileCanvas, 1, 1), 0.2, 0.2, 0.2), "tile top-left corner")
    assert(colorNear(pixel(tileCanvas, 10, 10), 0.2, 0.2, 0.2), "tile bottom-right corner")

    drawOn(tileCanvas, function()
        lovex.graphics.ninepatch(tileTex, 0, 0, 12, 12, {
            insets = 2,
            mode = "stretch",
        })
    end)
    local expectedStretch = { {1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {1, 1, 0}, {1, 1, 0} }
    for i, c in ipairs(expectedStretch) do
        local px = pixel(tileCanvas, 2 + i - 1, 6)
        assert(colorNear(px, c[1], c[2], c[3]), "stretch center column " .. i)
    end

    -- Source sub-rect selects an 8x8 region inside an atlas.
    local atlasData = love.image.newImageData(16, 16)
    for y = 0, 15 do
        for x = 0, 15 do
            atlasData:setPixel(x, y, 0, 0, 0, 1)
        end
    end
    fillTilePattern(atlasData, 4, 4)
    local atlas = love.graphics.newImage(atlasData)
    atlas:setFilter("nearest", "nearest")
    drawOn(tileCanvas, function()
        lovex.graphics.ninepatch(atlas, 0, 0, 12, 12, {
            source = { x = 4, y = 4, w = 8, h = 8 },
            insets = 2,
            mode = "tile",
        })
    end)
    for i, c in ipairs(expectedTile) do
        local px = pixel(tileCanvas, 2 + i - 1, 6)
        assert(colorNear(px, c[1], c[2], c[3]), "atlas source center column " .. i)
    end
    assert(colorNear(pixel(tileCanvas, 1, 1), 0.2, 0.2, 0.2), "atlas source uses sub-rect, not surrounding pixels")

    -- Small destinations compress insets and collapse the center instead of overlapping.
    local smallCanvas = love.graphics.newCanvas(4, 4)
    smallCanvas:setFilter("nearest", "nearest")
    drawOn(smallCanvas, function()
        lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { insets = 4 })
    end)
    assert(colorNear(pixel(smallCanvas, 0, 0), region[1][1], region[1][2], region[1][3]), "compressed top-left")
    assert(colorNear(pixel(smallCanvas, 1, 0), region[1][1], region[1][2], region[1][3]), "compressed top-left extent")
    assert(colorNear(pixel(smallCanvas, 2, 0), region[3][1], region[3][2], region[3][3]), "compressed top-right")
    assert(colorNear(pixel(smallCanvas, 0, 2), region[7][1], region[7][2], region[7][3]), "compressed bottom-left")
    assert(colorNear(pixel(smallCanvas, 3, 3), region[9][1], region[9][2], region[9][3]), "compressed bottom-right")

    -- Color tint, transform and no-insets stretch.
    local whiteData = love.image.newImageData(4, 4)
    for y = 0, 3 do
        for x = 0, 3 do
            whiteData:setPixel(x, y, 1, 1, 1, 1)
        end
    end
    local white = love.graphics.newImage(whiteData)
    white:setFilter("nearest", "nearest")
    drawOn(canvas, function()
        love.graphics.setColor(0.5, 0.25, 0.75, 1)
        lovex.graphics.ninepatch(white, 4, 4, 8, 8)
    end)
    assert(colorNear(at(8, 8), 0.5, 0.25, 0.75), "current color tint")

    drawOn(canvas, function()
        love.graphics.translate(3, 2)
        lovex.graphics.ninepatch(white, 0, 0, 4, 4, { insets = 1 })
    end)
    assert(colorNear(at(4, 3), 1, 1, 1), "current transform applies to destination")
    assert(at(2, 2)[4] < 0.01, "transformed destination does not draw at untransformed origin")

    -- Graphics state is restored, including after a validation error.
    local stateShader = love.graphics.newShader[[
        vec4 effect(vec4 color, Image tex, vec2 tc, vec2 screen_coords) {
            return Texel(tex, tc) * color;
        }
    ]]
    local stateCanvas = love.graphics.newCanvas(16, 16)
    local stateColor = {0.25, 0.5, 0.75, 0.8}
    drawOn(stateCanvas, function()
        love.graphics.setShader(stateShader)
        love.graphics.setColor(stateColor[1], stateColor[2], stateColor[3], stateColor[4])
        love.graphics.setBlendMode("add", "premultiplied")
        love.graphics.setScissor(0, 0, 16, 16)
        love.graphics.translate(2, 3)
        local tx, ty = love.graphics.transformPoint(1, 1)

        lovex.graphics.ninepatch(white, 0, 0, 4, 4, { insets = 1 })
        assert(love.graphics.getShader() == stateShader, "shader restored")
        local r, g, b, a = love.graphics.getColor()
        assert(near(r, stateColor[1]) and near(g, stateColor[2]) and near(b, stateColor[3]) and near(a, stateColor[4]), "color restored")
        local mode, alphaMode = love.graphics.getBlendMode()
        assert(mode == "add" and alphaMode == "premultiplied", "blend restored")
        local sx, sy, sw, sh = love.graphics.getScissor()
        assert(near(sx, 0) and near(sy, 0) and near(sw, 16) and near(sh, 16), "scissor restored")
        local ax, ay = love.graphics.transformPoint(1, 1)
        assert(near(ax, tx) and near(ay, ty), "transform restored")

        expectError(function()
            lovex.graphics.ninepatch(white, 0, 0, 4, 4, { insets = 60 })
        end, "insets")
        assert(love.graphics.getShader() == stateShader, "error leaves shader untouched")
        local r2, g2, b2, a2 = love.graphics.getColor()
        assert(near(r2, stateColor[1]) and near(g2, stateColor[2]) and near(b2, stateColor[3]) and near(a2, stateColor[4]), "error leaves color untouched")
    end)

    -- Validation errors.
    expectError(function() lovex.graphics.ninepatch(nil, 0, 0, 4, 4) end, "texture must be a love.graphics.Texture")
    expectError(function() lovex.graphics.ninepatch("nope", 0, 0, 4, 4) end, "texture must be a love.graphics.Texture")
    expectError(function() lovex.graphics.ninepatch(panel) end, "x must be a finite number")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 0, 4) end, "width must be a positive finite number")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 1 / 0) end, "height must be a positive finite number")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, 5) end, "settings must be a table")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { bogus = true }) end, "unknown ninepatch setting")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { insets = -1 }) end, "non-negative")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { insets = 1.5 }) end, "non-negative integer")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { insets = "x" }) end, "number or table")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { insets = { left = -1 } }) end, "non-negative")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { insets = { left = 1.5 } }) end, "non-negative integer")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { insets = { bogus = 1 } }) end, "unknown ninepatch insets field")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { insets = { left = 8, right = 8 } }) end, "left + right")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { insets = { top = 8, bottom = 8 } }) end, "top + bottom")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { mode = "repeat" }) end, "mode must be 'stretch' or 'tile'")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { mode = 1 }) end, "mode must be 'stretch' or 'tile'")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { source = 5 }) end, "source must be a table")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { source = { bogus = 1 } }) end, "unknown ninepatch source field")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { source = { x = 1.5 } }) end, "source 'x' must be an integer")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { source = { x = -1 } }) end, "inside texture bounds")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { source = { x = 8, w = 8 } }) end, "inside texture bounds")
    expectError(function() lovex.graphics.ninepatch(panel, 0, 0, 4, 4, { source = { w = 0 } }) end, "positive")

    print("LOVEX_GRAPHICS_TEST_OK")
    love.event.quit()
end
