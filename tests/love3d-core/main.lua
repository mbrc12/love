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

local function pixel(data, x, y)
    return { data:getPixel(x, y) }
end

function love.load()
    assert(type(love3d) == "table")
    assert(type(love3d.math) == "table")
    assert(type(love3d.math.Mat4) == "table")
    assert(type(love3d.math.Mat4.perspective) == "function")
    assert(type(love3d.camera) == "table")
    assert(type(love3d.camera.newPerspective) == "function")
    assert(type(love3d.mesh) == "table")
    assert(type(love3d.mesh.new) == "function")
    assert(type(love3d.mesh.newBox) == "function")
    assert(type(love3d.render) == "table")
    assert(type(love3d.render.draw) == "function")
    assert(love3d.math.Vec3 == lovex.math.Vec3, "Vec3 should be shared with lovex.math")

    local Vec3 = love3d.math.Vec3
    local Mat4 = love3d.math.Mat4

    -- Math: vectors, transforms, projections, inverse, multiplication.
    local v = Vec3(1, 2, 3)
    assert(v.x == 1 and v.y == 2 and v.z == 3)
    local shifted = Mat4.translation(4, 5, 6):transformPoint(Vec3(1, 2, 3))
    assert(near(shifted.x, 5) and near(shifted.y, 7) and near(shifted.z, 9))
    local scaled = Mat4.scale(2, 3, 4) * Vec3(1, 2, 3)
    assert(near(scaled.x, 2) and near(scaled.y, 6) and near(scaled.z, 12))
    local rotated = Mat4.rotationZ(math.pi / 2) * Vec3(1, 0, 0)
    assert(near(rotated.x, 0, 1e-5) and near(rotated.y, 1, 1e-5) and near(rotated.z, 0, 1e-5))
    local axisRot = Mat4.axisAngle(Vec3(0, 0, 1), math.pi / 2) * Vec3(1, 0, 0)
    assert(near(axisRot.x, 0, 1e-5) and near(axisRot.y, 1, 1e-5))
    local combo = Mat4.translation(2, 0, 0) * Mat4.scale(2)
    local comboPoint = combo:transformPoint(Vec3(1, 1, 1))
    assert(near(comboPoint.x, 4) and near(comboPoint.y, 2) and near(comboPoint.z, 2))
    local inv = combo:inverse()
    local roundtrip = inv * comboPoint
    assert(near(roundtrip.x, 1) and near(roundtrip.y, 1) and near(roundtrip.z, 1))
    local dir = Mat4.translation(10, 20, 30):transformDirection(Vec3(1, 0, 0))
    assert(near(dir.x, 1) and near(dir.y, 0) and near(dir.z, 0))
    local identity = Mat4.identity()
    local elements = { identity:getMatrix() }
    assert(#elements == 16 and elements[1] == 1 and elements[16] == 1 and elements[6] == 1)
    assert(Mat4.identity() == Mat4.identity())
    assert(identity:clone() == identity)
    expectError(function() Mat4.scale(0 / 0) end, "finite")
    expectError(function() Mat4.axisAngle(Vec3(0, 0, 0), 1) end, "non-zero")
    expectError(function() Mat4.perspective(0, 1, 0.1, 10) end, "fov")
    expectError(function() Mat4.perspective(1, 0, 0.1, 10) end, "aspect")
    expectError(function() Mat4.perspective(1, 1, 0, 10) end, "near")
    expectError(function() Mat4.perspective(1, 1, 2, 1) end, "far")
    expectError(function() Mat4.orthographic(1, 0, -1, 1, 0.1, 10) end, "right")
    local look = Mat4.lookAt(Vec3(0, 0, 3), Vec3(0, 0, 0), Vec3(0, 1, 0))
    local looked = look:transformPoint(Vec3(0, 0, 0))
    assert(near(looked.x, 0) and near(looked.y, 0) and near(looked.z, -3))
    expectError(function() Mat4.lookAt(Vec3(0, 0, 0), Vec3(0, 0, 0), Vec3(0, 1, 0)) end, "different")
    expectError(function() local _ = Mat4.perspective(1, 1, 0.1, 10) * 5 end, "Mat4 multiplication")

    -- Camera: projection/view, lookAt, and picking helpers.
    local camera = love3d.camera.newPerspective({
        position = Vec3(0, 0, 3),
        target = Vec3(0, 0, 0),
        fov = math.pi / 3,
        aspect = 1,
        near = 0.1,
        far = 100,
    })
    assert(camera:getPosition().z == 3)
    local camViewTarget = camera:getView():transformPoint(Vec3(0, 0, 0))
    assert(near(camViewTarget.x, 0) and near(camViewTarget.y, 0) and near(camViewTarget.z, -3))
    assert(camera:getFov() == math.pi / 3 and camera:getAspect() == 1)
    local sx, sy, sz = camera:worldToScreen(Vec3(0, 0, 0), 64, 64)
    assert(near(sx, 32, 1e-3) and near(sy, 32, 1e-3) and sz > 0 and sz < 1)
    local rayOrigin, rayDirection = camera:screenToRay(32, 32, 64, 64)
    assert(near(rayOrigin.x, 0, 1e-3) and near(rayOrigin.y, 0, 1e-3) and rayOrigin.z > 2 and rayOrigin.z < 3)
    assert(near(rayDirection.x, 0, 1e-3) and near(rayDirection.y, 0, 1e-3) and near(rayDirection.z, -1, 1e-3))
    local ortho = love3d.camera.newOrthographic({ position = Vec3(0, 0, 3), target = Vec3(0, 0, 0) })
    assert(ortho:getViewProjection() ~= nil)
    local returned = camera:setAspect(4 / 3)
    assert(returned == camera and near(camera:getAspect(), 4 / 3))
    camera:setAspect(1)
    expectError(function() love3d.camera.newPerspective({ bogus = 1 }) end, "unknown")
    expectError(function() love3d.camera.newPerspective({ fov = math.pi }) end, "fov")
    expectError(function() camera:lookAt(Vec3(0, 0, 0), Vec3(0, 0, 0), Vec3(0, 1, 0)) end, "different")

    -- Mesh: custom 3D vertices and box helper.
    local box = love3d.mesh.newBox(2, 4, 6)
    assert(box:getVertexCount() == 24 and box:getIndexCount() == 36)
    local minx, miny, minz, maxx, maxy, maxz = box:getBounds()
    assert(near(minx, -1) and near(maxx, 1) and near(miny, -2) and near(maxy, 2)
        and near(minz, -3) and near(maxz, 3))
    local custom = love3d.mesh.new({
        {0, 0, 0, 0, 0, 1, 0, 0},
        {1, 0, 0, 0, 0, 1, 1, 0},
        {0, 1, 0, 0, 0, 1, 0, 1},
    }, {1, 2, 3})
    assert(custom:getVertexCount() == 3 and custom:getIndexCount() == 3)
    local minimal = love3d.mesh.new({
        {0, 0, 0},
        {1, 0, 0},
        {0, 1, 0},
    })
    assert(minimal:getVertexCount() == 3 and minimal:getIndexCount() == 3)
    expectError(function() love3d.mesh.newBox(0) end, "positive")
    expectError(function() love3d.mesh.new({{0, 0}}) end, "required")
    expectError(function() love3d.mesh.new({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {1, 2, 4}) end, "out of range")
    expectError(function() love3d.mesh.new({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {1, 2}) end, "triangle list")

    -- Render a textured cube into a depth-enabled canvas and check depth, culling,
    -- texture sampling, and full graphics state restoration.
    local canvas = love.graphics.newCanvas(64, 64)
    canvas:setFilter("nearest", "nearest")

    local imageData = love.image.newImageData(4, 4)
    for y = 0, 3 do
        for x = 0, 3 do
            imageData:setPixel(x, y, 1, 0, 1, 1)
        end
    end
    local texture = love.graphics.newImage(imageData)
    texture:setFilter("nearest", "nearest")

    local cube = love3d.mesh.newBox()
    local depthCamera = love3d.camera.newPerspective({
        position = Vec3(0, 0, 3),
        target = Vec3(0, 0, 0),
        fov = math.pi / 3,
        aspect = 1,
        near = 0.1,
        far = 100,
    })

    love.graphics.push("all")
    love.graphics.setCanvas({ canvas, depth = true })
    love.graphics.clear(0.05, 0.07, 0.09, 1)
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.setShader()
    love.graphics.origin()
    love.graphics.setDepthMode()
    love.graphics.setMeshCullMode("none")
    love.graphics.setFrontFaceWinding("ccw")

    -- Draw the near green cube first, then the far red cube. Depth testing must keep
    -- the near cube visible at the center even though it was drawn first.
    love3d.render.draw(cube, depthCamera, {
        transform = Mat4.translation(0, 0, 1) * Mat4.scale(0.6),
        color = { 0, 1, 0, 1 },
        lit = false,
    })
    love3d.render.draw(cube, depthCamera, {
        transform = Mat4.scale(1.5),
        color = { 1, 0, 0, 1 },
        lit = false,
    })

    -- Set 2D state before a second draw and check it survives the draw call.
    love.graphics.setColor(0.2, 0.4, 0.6, 1)
    love.graphics.translate(3, 4)
    love.graphics.setDepthMode()
    love.graphics.setMeshCullMode("none")
    love.graphics.setFrontFaceWinding("ccw")
    love3d.render.draw(cube, depthCamera, {
        texture = texture,
        transform = Mat4.rotationY(0.45) * Mat4.rotationX(-0.25),
        lit = false,
        color = { 1, 1, 1, 1 },
    })
    local restoredR, restoredG, restoredB, restoredA = love.graphics.getColor()
    assert(near(restoredR, 0.2) and near(restoredG, 0.4) and near(restoredB, 0.6) and near(restoredA, 1))
    local restoredX, restoredY = love.graphics.transformPoint(0, 0)
    assert(near(restoredX, 3) and near(restoredY, 4))
    local compare, write = love.graphics.getDepthMode()
    assert(compare == "always" and write == false)
    assert(love.graphics.getMeshCullMode() == "none")
    assert(love.graphics.getFrontFaceWinding() == "ccw")
    assert(love.graphics.getShader() == nil)

    -- Restore defaults for a 2D rectangle drawn after the 3D pass.
    love.graphics.origin()
    love.graphics.setColor(1, 1, 0, 1)
    love.graphics.rectangle("fill", 4, 4, 8, 8)

    love.graphics.setCanvas()
    love.graphics.pop()

    local data = love.graphics.readbackTexture(canvas)
    local center = pixel(data, 32, 32)
    assert(center[2] > 0.75 and center[1] < 0.2 and center[3] < 0.2,
        ("depth/cull center pixel should be green, got %.2f %.2f %.2f"):format(center[1], center[2], center[3]))
    local bg = pixel(data, 1, 1)
    assert(near(bg[1], 0.05, 0.04) and near(bg[2], 0.07, 0.04) and near(bg[3], 0.09, 0.04))
    local rectPx = pixel(data, 8, 8)
    assert(rectPx[1] > 0.9 and rectPx[2] > 0.9 and rectPx[3] < 0.1, "2D rectangle after 3D draw")

    -- Textured cube with lit=false must sample the magenta texture.
    love.graphics.push("all")
    love.graphics.setCanvas({ canvas, depth = true })
    love.graphics.clear(0.05, 0.07, 0.09, 1)
    love.graphics.setShader()
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.origin()
    love3d.render.draw(cube, depthCamera, {
        texture = texture,
        transform = Mat4.rotationY(0.4) * Mat4.rotationX(-0.2),
        lit = false,
    })
    love.graphics.setCanvas()
    love.graphics.pop()
    local textured = love.graphics.readbackTexture(canvas)
    local tp = pixel(textured, 32, 32)
    assert(tp[1] > 0.75 and tp[3] > 0.75 and tp[2] < 0.2 and tp[4] > 0.9,
        ("textured center pixel should be magenta, got %.2f %.2f %.2f"):format(tp[1], tp[2], tp[3]))

    -- Lit textured draw also covers pixels.
    love.graphics.push("all")
    love.graphics.setCanvas({ canvas, depth = true })
    love.graphics.clear(0.05, 0.07, 0.09, 1)
    love.graphics.setShader()
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.origin()
    love3d.render.draw(cube, depthCamera, {
        texture = texture,
        transform = Mat4.rotationY(0.5) * Mat4.rotationX(-0.3),
        lit = true,
        ambient = 0.25,
        lightDirection = Vec3(0.5, 0.8, 0.6),
    })
    love.graphics.setCanvas()
    love.graphics.pop()
    local litData = love.graphics.readbackTexture(canvas)
    local lp = pixel(litData, 32, 32)
    assert(lp[1] > 0.15 and lp[3] > 0.15 and lp[4] > 0.9, "lit textured center pixel should be visible")

    -- Winding/culling check with a single triangle facing the camera (+Z).
    local frontTriangle = love3d.mesh.new({
        { -0.8, -0.8, 0, 0, 0, 1, 0, 0 },
        {  0.8, -0.8, 0, 0, 0, 1, 1, 0 },
        {  0.0,  0.8, 0, 0, 0, 1, 0.5, 1 },
    }, { 1, 2, 3 })
    local reversedTriangle = love3d.mesh.new({
        { -0.8, -0.8, 0, 0, 0, 1, 0, 0 },
        {  0.8, -0.8, 0, 0, 0, 1, 1, 0 },
        {  0.0,  0.8, 0, 0, 0, 1, 0.5, 1 },
    }, { 1, 3, 2 })

    local function drawTriangle(mesh, options)
        love.graphics.push("all")
        love.graphics.setCanvas({ canvas, depth = true })
        love.graphics.clear(0.05, 0.07, 0.09, 1)
        love.graphics.setShader()
        love.graphics.setColor(1, 1, 1, 1)
        love.graphics.origin()
        love3d.render.draw(mesh, depthCamera, options)
        love.graphics.setCanvas()
        love.graphics.pop()
        return pixel(love.graphics.readbackTexture(canvas), 32, 32)
    end

    local frontPx = drawTriangle(frontTriangle, { color = { 0, 0, 1, 1 }, lit = false })
    assert(frontPx[3] > 0.75 and frontPx[1] < 0.2 and frontPx[2] < 0.2,
        ("front-facing CCW triangle should render blue, got %.2f %.2f %.2f"):format(frontPx[1], frontPx[2], frontPx[3]))
    local culledPx = drawTriangle(reversedTriangle, { color = { 0, 0, 1, 1 }, lit = false })
    assert(culledPx[1] < 0.2 and culledPx[2] < 0.2 and culledPx[3] < 0.2,
        ("back-facing CW triangle should be culled, got %.2f %.2f %.2f"):format(culledPx[1], culledPx[2], culledPx[3]))
    local nonePx = drawTriangle(reversedTriangle, { color = { 0, 0, 1, 1 }, lit = false, cullMode = "none" })
    assert(nonePx[3] > 0.75, "cullMode='none' should render reversed triangle")

    -- Missing depth target gives a clear error and leaves the graphics stack intact.
    love.graphics.push("all")
    love.graphics.setCanvas(canvas)
    local stackBefore = love.graphics.getStackDepth()
    expectError(function()
        love3d.render.draw(cube, depthCamera, { lit = false })
    end, "depth")
    assert(love.graphics.getStackDepth() == stackBefore, "failed draw must restore graphics stack")
    love.graphics.setCanvas()
    love.graphics.pop()

    -- Option validation.
    local validT = Mat4.identity()
    expectError(function() love3d.render.draw(cube, depthCamera, { transform = "nope" }) end, "Mat4")
    expectError(function() love3d.render.draw(cube, depthCamera, { texture = 5 }) end, "Texture")
    expectError(function() love3d.render.draw(cube, depthCamera, { color = { 1, 2, 3 } }) end, "color")
    expectError(function() love3d.render.draw(cube, depthCamera, { ambient = 2 }) end, "ambient")
    expectError(function() love3d.render.draw(cube, depthCamera, { lightDirection = { 0, 0, 0 } }) end, "non-zero")
    expectError(function() love3d.render.draw(cube, depthCamera, { bogus = true }) end, "unknown")
    expectError(function() love3d.render.draw({}, depthCamera) end, "Mesh")
    expectError(function() love3d.render.draw(cube, {}) end, "Camera")

    print("LOVE3D_CORE_TEST_OK")
    love.event.quit()
end
