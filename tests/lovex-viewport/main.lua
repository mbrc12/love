local function near(a, b, eps)
    return math.abs(a - b) <= (eps or 1e-5)
end

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error")
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

function love.load()
    local viewport = lovex.viewport.new(64, 32)
    assert(viewport:getWidth() == 64 and viewport:getHeight() == 32)
    assert(viewport:getCameraMode() == "center")
    assert(viewport:getCanvas():getWidth() == 64)
    assert(viewport:getCanvas():getHeight() == 32)

    local camera = viewport:getCamera()
    assert(camera.x == 0 and camera.y == 0 and camera.zoom == 1 and camera.rotation == 0)

    local p = camera:worldToViewport(0, 0)
    assert(near(p.x, 32) and near(p.y, 16))
    local w = camera:viewportToWorld(32, 16)
    assert(near(w.x, 0) and near(w.y, 0))

    camera:setPosition(10, 20)
    p = camera:worldToViewport(10, 20)
    assert(near(p.x, 32) and near(p.y, 16))
    w = camera:viewportToWorld(32, 16)
    assert(near(w.x, 10) and near(w.y, 20))

    camera.zoom = 2
    p = camera:worldToViewport(11, 20)
    assert(near(p.x, 34) and near(p.y, 16))
    w = camera:viewportToWorld(34, 16)
    assert(near(w.x, 11) and near(w.y, 20))

    camera.rotation = math.pi / 2
    p = camera:worldToViewport(11, 20)
    assert(near(p.x, 32) and near(p.y, 18))
    w = camera:viewportToWorld(32, 18)
    assert(near(w.x, 11) and near(w.y, 20))

    local inverse = camera:getInverseTransform()
    local ix, iy = inverse:transformPoint(p.x, p.y)
    assert(near(ix, 11) and near(iy, 20))

    camera.rotation = 0
    camera.zoom = 1
    camera:setLimits(0, 0, 100, 100)
    camera:setPosition(-100, -100)
    assert(near(camera.x, 32) and near(camera.y, 16))
    camera:setPosition(1000, 1000)
    assert(near(camera.x, 68) and near(camera.y, 84))
    assert(camera:getLimits() == 0 and select(4, camera:getLimits()) == 100)

    camera:setRotation(math.pi / 2)
    camera:setPosition(-100, -100)
    assert(near(camera.x, 16) and near(camera.y, 32), "rotated limits must fit the view AABB")

    camera:clearLimits()
    assert(camera:getLimits() == nil)

    local topLeft = lovex.viewport.new(64, 32, { cameraMode = "topleft" })
    assert(topLeft:getCameraMode() == "topleft")
    local tl = topLeft:getCamera()
    p = tl:worldToViewport(0, 0)
    assert(near(p.x, 0) and near(p.y, 0))

    tl:setLimits(0, 0, 100, 100)
    tl:setPosition(-100, -100)
    assert(near(tl.x, 0) and near(tl.y, 0))
    tl:setPosition(1000, 1000)
    assert(near(tl.x, 36) and near(tl.y, 68))

    viewport:setSize(80, 40)
    assert(viewport:getCanvas():getWidth() == 80)
    assert(viewport:getCanvas():getHeight() == 40)

    camera:push()
    camera:pop()

    -- A pushed viewport saves the graphics state, sets its canvas, and replaces
    -- the transform with its camera. Popping restores the previous graphics state.
    love.graphics.setCanvas()
    love.graphics.origin()
    local initialCanvas = love.graphics.getCanvas()
    local vpA = lovex.viewport.new(64, 32)
    local vpB = lovex.viewport.new(32, 16, { cameraMode = "topleft" })
    vpA:getCamera():setPosition(10, 20)
    vpB:getCamera():setPosition(5, 7)

    love.graphics.translate(5, 7)
    vpA:push()
    assert(love.graphics.getCanvas() == vpA:getCanvas(), "push selects the viewport canvas")
    local tx, ty = love.graphics.transformPoint(10, 20)
    assert(near(tx, 32) and near(ty, 16), "push replaces the transform with the camera")
    vpB:push()
    assert(love.graphics.getCanvas() == vpB:getCanvas(), "nested push selects the nested canvas")
    tx, ty = love.graphics.transformPoint(5, 7)
    assert(near(tx, 0) and near(ty, 0), "nested push uses the nested camera")
    vpB:pop()
    assert(love.graphics.getCanvas() == vpA:getCanvas(), "pop restores the parent canvas")
    tx, ty = love.graphics.transformPoint(10, 20)
    assert(near(tx, 32) and near(ty, 16), "pop restores the parent camera transform")
    vpA:pop()
    assert(love.graphics.getCanvas() == initialCanvas, "pop restores the original canvas")
    tx, ty = love.graphics.transformPoint(0, 0)
    assert(near(tx, 5) and near(ty, 7), "pop restores the original transform")
    love.graphics.origin()

    expectError(function() vpA:pop() end, "no active viewport")
    vpA:push()
    vpB:push()
    expectError(function() vpA:pop() end, "not the active viewport")
    vpB:pop()
    love.graphics.push()
    expectError(function() vpA:pop() end, "graphics stack")
    love.graphics.pop()
    vpA:pop()
    love.graphics.origin()

    expectError(function() lovex.viewport.new(0, 32) end, "positive")
    expectError(function() lovex.viewport.new(64, 32, { cameraMode = "nope" }) end, "cameraMode")
    expectError(function() camera:setLimits(10, 0, 0, 10) end, "left <= right")

    -- A camera may outlive its viewport reference in Lua without a dangling C++ pointer.
    local detachedViewport = lovex.viewport.new(32, 32)
    local detachedCamera = detachedViewport:getCamera()
    detachedViewport = nil
    collectgarbage()
    expectError(function() detachedCamera:worldToViewport(0, 0) end, "destroyed")

    print("LOVEX_VIEWPORT_TEST_OK")
    love.event.quit()
end
