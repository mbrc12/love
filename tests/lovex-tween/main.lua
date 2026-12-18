local function near(a, b, eps)
    return math.abs(a - b) <= (eps or 1e-9)
end

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error")
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

function love.load()
    local tween = lovex.tween
    assert(type(tween) == "table")

    local names = {
        "linear",
        "quadIn", "quadOut", "quadInOut",
        "cubicIn", "cubicOut", "cubicInOut",
        "quartIn", "quartOut", "quartInOut",
        "quintIn", "quintOut", "quintInOut",
        "sineIn", "sineOut", "sineInOut",
        "expoIn", "expoOut", "expoInOut",
        "circIn", "circOut", "circInOut",
        "backIn", "backOut", "backInOut",
        "elasticIn", "elasticOut", "elasticInOut",
        "bounceIn", "bounceOut", "bounceInOut",
    }
    for _, name in ipairs(names) do
        local fn = tween[name]
        assert(type(fn) == "function", "missing tween function " .. name)
        assert(near(fn(0), 0, 1e-12), name .. " must start at 0")
        assert(near(fn(1), 1, 1e-12), name .. " must end at 1")
    end

    assert(near(tween.linear(0.25), 0.25))
    assert(near(tween.quadIn(0.5), 0.25))
    assert(near(tween.quadOut(0.5), 0.75))
    assert(near(tween.quadInOut(0.25), 0.125))
    assert(near(tween.cubicIn(0.5), 0.125))
    assert(near(tween.cubicOut(0.5), 0.875))
    assert(near(tween.quartIn(0.5), 0.0625))
    assert(near(tween.quintIn(0.5), 0.03125))
    assert(near(tween.sineIn(0.5), 1 - math.cos(math.pi / 4)))
    assert(near(tween.expoIn(0), 0) and near(tween.expoIn(1), 1))
    assert(near(tween.expoOut(0), 0) and near(tween.expoOut(1), 1))
    assert(near(tween.circIn(0.5), 1 - math.sqrt(0.75)))
    assert(tween.backOut(0.8) > 1, "backOut must overshoot")
    assert(tween.backIn(0.2) < 0, "backIn must undershoot")
    assert(tween.elasticOut(0.25) > 1 or tween.elasticOut(0.75) > 1)
    assert(tween.bounceOut(0.5) > 0.5)

    -- All ease families share the in/out symmetry around the midpoint.
    for _, family in ipairs({ "quad", "cubic", "quart", "quint", "sine", "expo", "circ", "back", "bounce" }) do
        local inFn = tween[family .. "In"]
        local outFn = tween[family .. "Out"]
        for _, t in ipairs({ 0, 0.1, 0.25, 0.5, 0.75, 0.9, 1 }) do
            assert(near(outFn(t), 1 - inFn(1 - t), 1e-9), family .. " symmetry at " .. t)
        end
    end

    expectError(function() tween.quadIn("0.5") end)
    expectError(function() tween.quadIn(0 / 0) end, "finite")
    expectError(function() tween.quadIn(math.huge) end, "finite")
    expectError(function() tween.cubicOut(nil) end)

    print("LOVEX_TWEEN_TEST_OK")
    love.event.quit()
end
