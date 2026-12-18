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

local function clear(canvas, r, g, b, a)
    love.graphics.push("all")
    love.graphics.setCanvas(canvas)
    love.graphics.clear(r or 0, g or 0, b or 0, a or 0)
    love.graphics.setCanvas()
    love.graphics.pop()
end

local function pixel(canvas, x, y)
    local data = love.graphics.readbackTexture(canvas)
    return data:getPixel(x, y)
end

function love.load()
    assert(type(lovex.render.newDraw) == "function")
    assert(lovex.draw == nil and lovex.screen == nil)
    assert(lovex.render.Draw == nil and lovex.render.ScreenManager == nil)

    local w, h = 32, 24
    local vp1 = lovex.viewport.new(w, h, { cameraMode = "topleft" })
    local vp2 = lovex.viewport.new(w, h, { cameraMode = "topleft" })
    local small = lovex.viewport.new(16, 16, { cameraMode = "topleft" })
    local composite = love.graphics.newCanvas(w, h)

    local postShader = love.graphics.newShader[[
        extern number gain;
        vec4 effect(vec4 color, Image tex, vec2 tc, vec2 screen_coords) {
            vec4 pixel = Texel(tex, tc) * color;
            return vec4(pixel.r * gain, pixel.g, pixel.b, pixel.a);
        }
    ]]
    local gainEffect = lovex.post.newEffect({ name = "gain", shader = postShader, params = { gain = 1 } })
    local postChain = lovex.post.newChain({ effects = { gainEffect }, clear = { 0, 0, 0, 1 } })

    expectError(function() lovex.render.newDraw(5) end, "layers must be a table")
    expectError(function() lovex.render.newDraw({}) end, "non-empty")
    expectError(function() lovex.render.newDraw("nope") end, "layers must be a table")

    local function expectLayersError(layers, needle)
        expectError(function() lovex.render.newDraw(layers) end, needle)
    end
    expectLayersError({ { name = "a", viewport = small }, { name = "a", viewport = vp1 } }, "duplicate layer")
    expectLayersError({ { name = "a", viewport = vp1, extra = 1 } }, "unknown layer field")
    expectLayersError({ { name = "a", viewport = vp1, clear = "red" } }, "clear must be")
    expectLayersError({ { name = "a", viewport = vp1, composite = 1 } }, "composite must be a function")
    expectLayersError({ { name = "a", viewport = vp1, placement = "nope" } }, ".placement must be a love.math.Transform")
    expectLayersError({ { name = "a", viewport = vp1, pointer = "yes" } }, "pointer must be a boolean")
    expectLayersError({
        { name = "a", viewport = vp1, pointer = true },
        { name = "b", viewport = vp2, pointer = true },
    }, "only one layer")
    expectLayersError({
        { name = "a", viewport = vp1, pointer = true, placement = love.math.newTransform(0, 0, 0, 0, 0) },
    }, "not invertible")
    expectLayersError({ { name = "a", viewport = vp1, blend = "alpha" } }, "blend must be a table")
    expectLayersError({ { name = "a", viewport = vp1, blend = { mode = "bogus" } } }, "unknown layer.blend.mode")
    expectLayersError({ { name = "a", viewport = vp1, blend = { mode = "multiply", alphaMode = "alphamultiply" } } }, "premultiplied")
    expectLayersError({ { name = "a", viewport = vp1, blend = { nope = true } } }, "unknown layer.blend field")
    expectLayersError({ { name = "a", viewport = vp1, postprocess = "nope" } }, ".postprocess must be a lovex.post.Chain")

    -- Draw owns its layer table through d.layers; updateLayers applies changes.
    local placement = love.math.newTransform(4, 2, 0, 1, 1)
    local layers = {
        {
            name = "main",
            viewport = vp1,
            clear = { 0, 0, 0, 0 },
            placement = placement,
            pointer = true,
        },
        {
            name = "ui",
            viewport = vp2,
            clear = { 0, 0, 0, 0 },
            blend = { mode = "alpha", alphaMode = "premultiplied" },
        },
    }
    local draw = lovex.render.newDraw(layers)
    assert(draw.layers == layers)
    assert(draw:isActive() == false)
    expectError(function() draw:add("main", function() end) end, "begin")

    -- Viewport size is checked against the composite at begin.
    local smallDraw = lovex.render.newDraw({ { name = "small", viewport = small } })
    expectError(function() smallDraw:begin(composite) end, "must match target")
    expectError(function() draw:begin("nope") end, "must be a Canvas")
    expectError(function() draw:begin() end, "must be a Canvas")
    expectError(function() draw:finish() end, "begin")

    -- Valid frame: stable z sorting, camera transform, placement and compositing.
    local log = {}
    clear(composite, 0, 0, 0, 1)
    draw:begin(composite)
    assert(draw:isActive())
    draw:add("main", 2, function()
        log[#log + 1] = "main2"
        love.graphics.setColor(1, 0, 0, 1)
        love.graphics.rectangle("fill", 0, 0, 8, 8)
    end)
    draw:add("main", 1, function()
        log[#log + 1] = "main1"
        local x, y = love.graphics.transformPoint(0, 0)
        assert(near(x, 0) and near(y, 0), "main pass starts in camera coordinates")
    end)
    draw:add("ui", function()
        log[#log + 1] = "ui"
        love.graphics.setColor(0, 0, 1, 1)
        love.graphics.rectangle("fill", 10, 10, 4, 4)
    end)
    expectError(function() draw:add("missing", function() end) end, "unknown layer")
    expectError(function() draw:add("main", "bad", function() end) end)
    local result = draw:finish()
    assert(result == composite and draw:isActive() == false)
    assert(table.concat(log, ",") == "main1,main2,ui")

    local r, g, b, a = pixel(composite, 5, 4)
    assert(r > 0.9 and g < 0.1 and b < 0.1 and a > 0.9, "placed main pixel")
    r, g, b = pixel(composite, 12, 12)
    assert(r < 0.1 and g < 0.1 and b > 0.9, "ui pixel")

    -- Changing draw.layers requires updateLayers before the next frame.
    draw.layers = {
        {
            name = "main",
            viewport = vp1,
            clear = { 0, 0, 0, 0 },
            pointer = true,
        },
    }
    expectError(function() draw:begin(composite) end, "updateLayers")
    draw:updateLayers()
    clear(composite, 0, 0, 0, 1)
    draw:begin(composite)
    draw:add("main", function()
        love.graphics.setColor(1, 1, 0, 1)
        love.graphics.rectangle("fill", 1, 1, 3, 3)
    end)
    draw:finish()
    r, g, b = pixel(composite, 2, 2)
    assert(r > 0.9 and g > 0.9 and b < 0.1, "updated layers applied")

    -- Mutating d.layers entries and calling updateLayers applies placement.
    draw.layers[1].placement = love.math.newTransform(4, 2)
    draw:updateLayers()
    clear(composite, 0, 0, 0, 0)
    draw:begin(composite)
    draw:add("main", function()
        love.graphics.setColor(0, 1, 0, 1)
        love.graphics.rectangle("fill", 0, 0, 2, 2)
    end)
    draw:finish()
    r, g, b = pixel(composite, 5, 3)
    assert(g > 0.9 and r < 0.1, "mutated layer placement applied after updateLayers")
    r, g, b, a = pixel(composite, 1, 1)
    assert(a < 0.1, "placement leaves original pixel transparent")

    -- Restore main layer config for the remaining tests.
    draw.layers = layers
    draw:updateLayers()

    -- Custom compositing runs with placement active.
    local customCalls = 0
    draw.layers = {
        {
            name = "main",
            viewport = vp1,
            clear = { 0, 0, 0, 0 },
            placement = placement,
            composite = function(layerCanvas, compositeCanvas)
                customCalls = customCalls + 1
                assert(layerCanvas:getWidth() == w and compositeCanvas:getWidth() == w)
                local tx, ty = love.graphics.transformPoint(0, 0)
                assert(near(tx, 4) and near(ty, 2), "composite placement transform")
                love.graphics.setColor(1, 1, 1, 1)
                love.graphics.draw(layerCanvas, 0, 0)
            end,
        },
    }
    draw:updateLayers()
    clear(composite, 0, 0, 0, 1)
    draw:begin(composite)
    draw:add("main", function()
        love.graphics.setColor(0, 1, 0, 1)
        love.graphics.rectangle("fill", 0, 0, 4, 4)
    end)
    draw:finish()
    assert(customCalls == 1)
    r, g, b = pixel(composite, 5, 3)
    assert(r < 0.1 and g > 0.9 and b < 0.1, "custom composite pixel")

    -- Declarative blend state.
    clear(composite, 0, 0, 1, 1)
    draw.layers = {
        {
            name = "main",
            viewport = vp1,
            clear = { 0, 0, 0, 0 },
            blend = { mode = "add", alphaMode = "premultiplied" },
        },
    }
    draw:updateLayers()
    draw:begin(composite)
    draw:add("main", function()
        love.graphics.setColor(1, 0, 0, 1)
        love.graphics.rectangle("fill", 0, 0, w, h)
    end)
    draw:finish()
    r, g, b = pixel(composite, 1, 1)
    assert(r > 0.9 and g < 0.1 and b > 0.9, "additive blend compositing")

    -- clear=false keeps viewport canvas contents between frames.
    draw.layers = { { name = "main", viewport = vp2, clear = false } }
    draw:updateLayers()
    love.graphics.push("all")
    love.graphics.setCanvas(vp2:getCanvas())
    love.graphics.clear(0, 0, 0, 0)
    love.graphics.setColor(1, 0, 1, 1)
    love.graphics.rectangle("fill", 2, 2, 4, 4)
    love.graphics.setCanvas()
    love.graphics.pop()
    clear(composite, 0, 0, 0, 1)
    draw:begin(composite)
    draw:finish()
    r, g, b = pixel(composite, 3, 3)
    assert(r > 0.9 and b > 0.9, "clear=false keeps canvas")

    -- abort resets the active frame but keeps layer configuration.
    draw.layers = layers
    draw:updateLayers()
    draw:begin(composite)
    assert(draw:isActive())
    draw:add("main", function() end)
    draw:abort()
    assert(draw:isActive() == false)
    expectError(function() draw:add("main", function() end) end, "begin")
    draw:begin(composite)
    draw:add("main", function()
        love.graphics.setColor(0, 0, 0, 1)
        love.graphics.rectangle("fill", 0, 0, w, h)
    end)
    draw:finish()
    assert(not draw:isActive())

    -- Errors inside callbacks release graphics state and frame state.
    draw:begin(composite)
    draw:add("main", function() error("boom") end)
    expectError(function() draw:finish() end, "boom")
    assert(draw:isActive() == false)
    draw:begin(composite)
    draw:add("main", function()
        love.graphics.setColor(1, 1, 1, 1)
        love.graphics.rectangle("fill", 0, 0, 2, 2)
    end)
    draw:finish()

    -- Error inside composite callback also cleans up.
    draw.layers = {
        {
            name = "main",
            viewport = vp1,
            composite = function() error("composite boom") end,
        },
    }
    draw:updateLayers()
    draw:begin(composite)
    expectError(function() draw:finish() end, "composite boom")
    assert(draw:isActive() == false)

    -- Nested custom viewport push/pop inside a layer callback.
    local customVp = lovex.viewport.new(8, 8, { cameraMode = "topleft" })
    draw.layers = { { name = "main", viewport = vp1, clear = { 0, 0, 0, 0 } } }
    draw:updateLayers()
    clear(composite, 0, 0, 0, 1)
    draw:begin(composite)
    draw:add("main", function()
        local x, y = love.graphics.transformPoint(0, 0)
        assert(near(x, 0) and near(y, 0))
        customVp:push()
        love.graphics.clear(0, 1, 0, 1)
        x, y = love.graphics.transformPoint(0, 0)
        assert(near(x, 0) and near(y, 0), "custom viewport camera active")
        customVp:pop()
        x, y = love.graphics.transformPoint(0, 0)
        assert(near(x, 0) and near(y, 0), "main viewport restored")
    end)
    draw:finish()
    local cr, cg, cb = pixel(customVp:getCanvas(), 2, 2)
    assert(near(cg, 1) and near(cr, 0) and near(cb, 0), "custom viewport rendered")

    -- Unbalanced custom viewport aborts and restores frame state.
    draw:begin(composite)
    draw:add("main", function() customVp:push() end)
    expectError(function() draw:finish() end, "not the active viewport")
    assert(not draw:isActive())
    expectError(function() customVp:pop() end, "no active viewport")

    -- A layer postprocess chain runs after the layer commands and before compositing.
    -- The chain object is kept by reference, so mutating its effects later applies automatically.
    draw.layers = {
        {
            name = "main",
            viewport = vp1,
            clear = { 0, 0, 0, 0 },
            postprocess = postChain,
        },
    }
    draw:updateLayers()
    gainEffect.gain = 1
    clear(composite, 0, 0, 0, 0)
    draw:begin(composite)
    draw:add("main", function()
        love.graphics.setColor(1, 1, 1, 1)
        love.graphics.rectangle("fill", 0, 0, 4, 4)
    end)
    draw:finish()
    r, g, b = pixel(composite, 1, 1)
    assert(r > 0.9 and g > 0.9 and b > 0.9, "postprocess layer with gain 1")

    gainEffect.gain = 0.25
    clear(composite, 0, 0, 0, 0)
    draw:begin(composite)
    draw:add("main", function()
        love.graphics.setColor(1, 1, 1, 1)
        love.graphics.rectangle("fill", 0, 0, 4, 4)
    end)
    draw:finish()
    r, g, b, a = pixel(composite, 1, 1)
    assert(near(r, 0.25, 0.06) and g > 0.9 and b > 0.9, "mutated postprocess chain applied without updateLayers")

    -- Custom composite callbacks receive the postprocessed layer canvas.
    local postprocessedCanvas
    draw.layers = {
        {
            name = "main",
            viewport = vp1,
            clear = { 0, 0, 0, 0 },
            postprocess = postChain,
            composite = function(layerCanvas, compositeCanvas)
                postprocessedCanvas = layerCanvas
                love.graphics.setColor(1, 1, 1, 1)
                love.graphics.draw(layerCanvas, 0, 0)
            end,
        },
    }
    draw:updateLayers()
    gainEffect.gain = 0.5
    clear(composite, 0, 0, 0, 0)
    draw:begin(composite)
    draw:add("main", function()
        love.graphics.setColor(1, 1, 1, 1)
        love.graphics.rectangle("fill", 0, 0, 4, 4)
    end)
    draw:finish()
    assert(postprocessedCanvas ~= nil)
    r, g, b = pixel(postprocessedCanvas, 1, 1)
    assert(near(r, 0.5, 0.06) and g > 0.9 and b > 0.9, "custom composite receives processed layer canvas")

    -- Inline composite canvas survives finish when Lua holds no other reference.
    draw.layers = { { name = "main", viewport = vp1 } }
    draw:updateLayers()
    draw:begin(love.graphics.newCanvas(w, h))
    draw:add("main", function() end)
    collectgarbage("collect")
    local inlineResult = draw:finish()
    assert(inlineResult ~= nil)

    -- Pointer transform composes placement inverse then camera inverse.
    draw.layers = layers
    draw:updateLayers()
    local ptr = draw:getPointerTransform()
    assert(ptr ~= nil)
    local wx, wy = ptr:transformPoint(6, 4)
    assert(near(wx, 2) and near(wy, 2), ("pointer transform got %s,%s"):format(tostring(wx), tostring(wy)))

    -- A layer list without a pointer layer has no pointer transform.
    draw.layers = { { name = "main", viewport = vp1 } }
    draw:updateLayers()
    assert(draw:getPointerTransform() == nil)

    print("LOVEX_RENDER_DRAW_TEST_OK")
    love.event.quit()
end
