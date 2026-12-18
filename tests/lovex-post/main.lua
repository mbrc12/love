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

local function canvas(w, h)
    local c = love.graphics.newCanvas(w, h)
    c:setFilter("nearest", "nearest")
    return c
end

local function fill(c, r, g, b, a)
    love.graphics.push("all")
    love.graphics.setCanvas(c)
    love.graphics.clear(r or 0, g or 0, b or 0, a or 0)
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.setCanvas()
    love.graphics.pop()
end

local function pixel(c, x, y)
    local data = love.graphics.readbackTexture(c)
    return { data:getPixel(x, y) }
end

local function rgbNear(px, r, g, b, eps)
    return near(px[1], r, eps) and near(px[2], g, eps) and near(px[3], b, eps)
end

function love.load()
    local pp = lovex.post
    assert(type(pp.newChain) == "function")
    assert(type(pp.newEffect) == "function")
    assert(type(pp.effects) == "table")
    for _, name in ipairs({ "glow", "chromaSep", "scanlines", "phosphor", "filmGrain" }) do
        assert(type(pp.effects[name]) == "function", "missing effect " .. name)
    end

    -- Create every shader and effect before any expected-error tests.
    local gainShader = love.graphics.newShader[[
        extern number gain;
        extern vec3 tint;
        vec4 effect(vec4 color, Image tex, vec2 tc, vec2 screen_coords) {
            vec4 p = Texel(tex, tc) * color;
            return vec4(p.rgb * gain * tint, p.a);
        }
    ]]
    local offsetShader = love.graphics.newShader[[
        extern number offset;
        vec4 effect(vec4 color, Image tex, vec2 tc, vec2 screen_coords) {
            vec4 p = Texel(tex, tc) * color;
            return vec4(clamp(p.r + offset, 0.0, 1.0), p.g, p.b, p.a);
        }
    ]]

    local gainFx = pp.newEffect({
        name = "gain",
        shader = gainShader,
        params = { gain = 1, tint = { 1, 1, 1 } },
    })
    local offsetFx = pp.newEffect({ name = "offset", shader = offsetShader, params = { offset = 0 } })

    local glow = pp.effects.glow()
    local chroma = pp.effects.chromaSep()
    local scan = pp.effects.scanlines()
    local phosphor = pp.effects.phosphor()
    local grain = pp.effects.filmGrain()

    assert(gainFx.name == "gain" and gainFx.enabled == true and near(gainFx.gain, 1))
    local tint = gainFx.tint
    assert(type(tint) == "table" and #tint == 3 and near(tint[1], 1) and near(tint[2], 1) and near(tint[3], 1))
    assert(offsetFx.name == "offset" and near(offsetFx.offset, 0))
    assert(glow.name == "glow" and near(glow.minLuma, 0.7) and near(glow.strength, 1))
    assert(chroma.name == "chromaSep" and near(chroma.angle, 0) and near(chroma.radius, 0.3))
    assert(scan.name == "scanlines" and near(scan.width, 2) and near(scan.thickness, 0.8) and near(scan.opacity, 0.3))
    local scanColor = scan.color
    assert(type(scanColor) == "table" and #scanColor == 3)
    assert(phosphor.name == "phosphor" and near(phosphor.strength, 0.18))
    assert(grain.name == "filmGrain" and near(grain.strength, 0.08) and near(grain.size, 1) and near(grain.seed, 0))

    gainFx.gain = 0.5
    offsetFx.offset = 0.25
    gainFx.tint = { 1, 0.5, 1 }
    assert(near(gainFx.gain, 0.5) and near(offsetFx.offset, 0.25))
    tint = gainFx.tint
    assert(near(tint[2], 0.5))

    -- Caller graphics state restoration across chain:apply.
    local settingsSource = canvas(4, 4)
    fill(settingsSource, 0.8, 0.4, 0.2, 1)
    local stateTarget = canvas(6, 6)
    local stateShader = gainShader
    love.graphics.push("all")
    love.graphics.setCanvas(stateTarget)
    love.graphics.setShader(stateShader)
    love.graphics.setColor(0.2, 0.3, 0.4, 0.5)
    love.graphics.setBlendMode("add", "premultiplied")
    love.graphics.setScissor(1, 1, 2, 2)
    local br, bg, bb, ba = love.graphics.getColor()
    local bmode, balpha = love.graphics.getBlendMode()
    local bsx, bsy, bw, bh = love.graphics.getScissor()
    love.graphics.pop()

    love.graphics.setCanvas(stateTarget)
    love.graphics.setShader(stateShader)
    love.graphics.setColor(0.2, 0.3, 0.4, 0.5)
    love.graphics.setBlendMode("add", "premultiplied")
    love.graphics.setScissor(1, 1, 2, 2)

    local function checkStateRestored()
        local active = love.graphics.getCanvas()
        assert(active ~= nil and active:getWidth() == 6 and active:getHeight() == 6)
        assert(love.graphics.getShader() ~= nil)
        local r, g, b, a = love.graphics.getColor()
        assert(near(r, br) and near(g, bg) and near(b, bb) and near(a, ba))
        local mode, alpha = love.graphics.getBlendMode()
        assert(mode == bmode and alpha == balpha)
        local sx, sy, sw, sh = love.graphics.getScissor()
        assert(near(sx, bsx) and near(sy, bsy) and near(sw, bw) and near(sh, bh))
    end

    local passChain = pp.newChain({ clear = { 0, 0, 0, 0 } })
    local pass = passChain:apply(settingsSource)
    checkStateRestored()
    assert(pass:getPixelWidth() == 4 and pass:getPixelHeight() == 4)
    local px = pixel(pass, 1, 1)
    assert(rgbNear(px, 0.8, 0.4, 0.2, 1 / 255 + 0.01))

    local scaled = passChain:apply(settingsSource, { width = 8, height = 8 })
    checkStateRestored()
    assert(scaled:getPixelWidth() == 8 and scaled:getPixelHeight() == 8)
    px = pixel(scaled, 3, 3)
    assert(rgbNear(px, 0.8, 0.4, 0.2, 1 / 255 + 0.01))

    love.graphics.setCanvas()
    love.graphics.setShader()
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.setBlendMode("alpha", "alphamultiply")
    love.graphics.setScissor()

    -- Custom effects, ordering, enable flag and updates.
    local chain = pp.newChain({ effects = { gainFx, offsetFx } })
    assert(chain:getEffect("gain") == gainFx)
    assert(chain:getEffect("offset") == offsetFx)
    assert(chain:getEffect("missing") == nil)
    local out = chain:apply(settingsSource)
    px = pixel(out, 0, 0)
    assert(rgbNear(px, 0.65, 0.1, 0.1, 0.02), ("got %s,%s,%s"):format(px[1], px[2], px[3]))

    gainFx.gain = 1
    offsetFx.offset = 0
    out = chain:apply(settingsSource)
    px = pixel(out, 0, 0)
    assert(rgbNear(px, 0.8, 0.2, 0.2, 0.02))

    offsetFx.enabled = false
    gainFx.enabled = false
    out = chain:apply(settingsSource)
    px = pixel(out, 0, 0)
    assert(rgbNear(px, 0.8, 0.4, 0.2, 0.02))

    local addChain = pp.newChain({ effects = { offsetFx } })
    addChain:add(gainFx)
    offsetFx.enabled = true
    offsetFx.offset = 0.1
    gainFx.enabled = true
    gainFx.gain = 0.5
    gainFx.tint = { 1, 1, 1 }
    out = addChain:apply(settingsSource)
    px = pixel(out, 0, 0)
    assert(rgbNear(px, 0.45, 0.2, 0.1, 0.02))

    -- Glow: threshold + blur + additive combine.
    local glowSource = canvas(16, 16)
    fill(glowSource, 0, 0, 0, 1)
    love.graphics.push("all")
    love.graphics.setCanvas(glowSource)
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.rectangle("fill", 7, 7, 2, 2)
    love.graphics.pop()
    local glowChain = pp.newChain({ effects = { glow } })
    glow.strength = 1.5
    local glowOut = glowChain:apply(glowSource)
    px = pixel(glowOut, 5, 5)
    assert(px[1] > 0.005, "glow should spread beyond bright pixels")
    local center = pixel(glowOut, 7, 7)
    assert(center[1] >= 0.99)
    px = pixel(glowOut, 0, 0)
    assert(px[1] < 0.01)
    glow.strength = 0
    glowOut = glowChain:apply(glowSource)
    px = pixel(glowOut, 5, 5)
    assert(px[1] < 0.01, "zero strength should not blur")

    -- Chroma separation: red shifts left, blue shifts right.
    local chromaSource = canvas(8, 2)
    fill(chromaSource, 0, 0, 0, 1)
    love.graphics.push("all")
    love.graphics.setCanvas(chromaSource)
    love.graphics.setColor(1, 0, 0, 1)
    love.graphics.rectangle("fill", 0, 0, 1, 2)
    love.graphics.setColor(0, 1, 0, 1)
    love.graphics.rectangle("fill", 1, 0, 1, 2)
    love.graphics.setColor(0, 0, 1, 1)
    love.graphics.rectangle("fill", 2, 0, 1, 2)
    love.graphics.pop()
    chroma.radius = 1
    chroma.angle = 0
    local chromaChain = pp.newChain({ effects = { chroma } })
    local chromaOut = chromaChain:apply(chromaSource)
    px = pixel(chromaOut, 1, 0)
    assert(near(px[1], 1, 0.02) and near(px[2], 1, 0.02) and near(px[3], 1, 0.02),
        ("chroma expected white, got %s,%s,%s"):format(px[1], px[2], px[3]))
    chroma.radius = 0
    chromaOut = chromaChain:apply(chromaSource)
    px = pixel(chromaOut, 1, 0)
    assert(rgbNear(px, 0, 1, 0, 0.02))

    -- Scanlines: sinusoidal darkening controlled by width/opacity/color.
    local scanSource = canvas(4, 8)
    fill(scanSource, 1, 1, 1, 1)
    local scanChain = pp.newChain({ effects = { scan } })
    scan.width = 2
    scan.phase = 0
    scan.thickness = 1
    scan.opacity = 1
    scan.color = { 0, 0, 0 }
    local scanOut = scanChain:apply(scanSource)
    local bright = pixel(scanOut, 0, 0)
    local dark = pixel(scanOut, 0, 2)
    assert(bright[1] > 0.8, "scanline peak: " .. bright[1])
    assert(dark[1] < 0.2, "scanline trough: " .. dark[1])
    scan.opacity = 0
    scanOut = scanChain:apply(scanSource)
    px = pixel(scanOut, 0, 2)
    assert(near(px[1], 1, 0.01))
    scan.opacity = 1
    scan.color = { 1, 0, 0 }
    scanOut = scanChain:apply(scanSource)
    px = pixel(scanOut, 0, 2)
    assert(px[1] > 0.95 and px[2] < 0.2, "scanline color should tint dark line")

    -- Phosphor: RGB triad mask depends on target pixel column.
    local phosphorSource = canvas(3, 1)
    fill(phosphorSource, 1, 1, 1, 1)
    phosphor.strength = 1
    local phosphorChain = pp.newChain({ effects = { phosphor } })
    local phosphorOut = phosphorChain:apply(phosphorSource)
    local p0, p1, p2 = pixel(phosphorOut, 0, 0), pixel(phosphorOut, 1, 0), pixel(phosphorOut, 2, 0)
    assert(p0[1] > p0[2] and p1[2] > p1[1] and p2[3] > p2[1],
        "phosphor triad mask mismatch")
    phosphor.strength = 0
    phosphorOut = phosphorChain:apply(phosphorSource)
    px = pixel(phosphorOut, 1, 0)
    assert(rgbNear(px, 1, 1, 1, 0.01))

    -- Film grain: seeded, animated via seed, strength 0 leaves source unchanged.
    local grainSource = canvas(8, 8)
    fill(grainSource, 0.5, 0.5, 0.5, 1)
    local grainChain = pp.newChain({ effects = { grain } })
    grain.strength = 0.5
    grain.size = 1
    grain.seed = 1
    local grainA = grainChain:apply(grainSource)
    local rowA = {}
    local differs = false
    for i = 0, 7 do
        local p = pixel(grainA, i, 0)
        rowA[i] = p[1]
        if math.abs(p[1] - 0.5) > 0.02 then differs = true end
    end
    assert(differs, "film grain should perturb pixels")
    grain.seed = 2
    local grainB = grainChain:apply(grainSource)
    local changed = false
    for i = 0, 7 do
        local q = pixel(grainB, i, 0)
        if math.abs(rowA[i] - q[1]) > 1e-4 then changed = true end
    end
    assert(changed, "film grain seed should change grain")
    grain.strength = 0
    local grainC = grainChain:apply(grainSource)
    px = pixel(grainC, 0, 0)
    assert(rgbNear(px, 0.5, 0.5, 0.5, 0.01))

    -- All predefined effects compose in one chain and resize to target.
    local allChain = pp.newChain({
        filter = "nearest",
        clear = { 0, 0, 0, 1 },
        effects = { glow, chroma, scan, phosphor, grain },
    })
    local allOut = allChain:apply(glowSource, { width = 32, height = 32 })
    assert(allOut:getPixelWidth() == 32 and allOut:getPixelHeight() == 32)

    expectError(function() pp.newEffect(5) end, "spec must be a table")
    expectError(function() pp.newEffect({ shader = gainShader }) end, "name must be")
    expectError(function() pp.newEffect({ name = "x", shader = "nope" }) end, "love.graphics.Shader")
    expectError(function() pp.newEffect({ name = "x", shader = gainShader, extra = 1 }) end, "unknown newEffect field")
    expectError(function()
        pp.newEffect({ name = "missingUniform", shader = offsetShader, params = { missing = 1 } })
    end, "no active uniform")
    expectError(function()
        pp.newEffect({ name = "badVector", shader = gainShader, params = { tint = { 1, 1 } } })
    end, "must have 3 components")
    expectError(function()
        pp.newEffect({ name = "badParam", shader = gainShader, params = { name = 1 } })
    end, "reserved")

    expectError(function() gainFx.gain = "fast" end, "finite number")
    expectError(function() gainFx.gain = math.huge end, "finite number")
    expectError(function() gainFx.tint = { 1, 2 } end, "3 components")
    expectError(function() gainFx.nope = 1 end, "no parameter")
    expectError(function() gainFx.name = "other" end, "read-only")
    expectError(function() gainFx.enabled = "yes" end, "boolean")

    expectError(function() glow.minLuma = 2 end, "between")
    expectError(function() glow.strength = -1 end, "at least")
    expectError(function() glow.unknown = 1 end, "no parameter")
    expectError(function() chroma.radius = -0.1 end, "at least")
    expectError(function() scan.width = 0 end, "greater than")
    expectError(function() scan.thickness = 0 end, "greater than")
    expectError(function() scan.opacity = 2 end, "between")
    expectError(function() scan.color = { 1, 0, 0, 1 } end, "3 components")
    expectError(function() phosphor.strength = 2 end, "between")
    expectError(function() grain.size = 0.5 end, "at least 1")
    expectError(function() grain.seed = math.huge end, "finite")
    expectError(function() pp.effects.glow({ nope = 1 }) end, "no parameter")
    expectError(function() pp.effects.glow({ minLuma = "x" }) end, "finite number")

    expectError(function() pp.newChain(5) end, "settings must be a table")
    expectError(function() pp.newChain({ filter = "cubic" }) end, "filter must be")
    expectError(function() pp.newChain({ format = "nope" }) end, "unknown newChain format")
    expectError(function() pp.newChain({ clear = "red" }) end, "clear must be")
    expectError(function() pp.newChain({ effects = "nope" }) end, "effects must be")
    expectError(function() pp.newChain({ effects = { 1 } }) end, "Effect expected")
    expectError(function() passChain:apply(settingsSource, { width = 0 }) end, "width must be")
    expectError(function() passChain:apply(settingsSource, { height = 1.5 }) end, "height must be")
    expectError(function() passChain:apply(settingsSource, { nope = 1 }) end, "unknown chain.apply option")
    expectError(function() passChain:apply("nope") end, "source must be a Texture")
    expectError(function() addChain:add(1) end, "Effect expected")
    expectError(function() addChain:getEffect(1) end, "name must be a string")

    print("LOVEX_POST_TEST_OK")
    love.event.quit()
end
