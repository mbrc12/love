local function near(a, b, eps)
    return math.abs(a - b) <= (eps or 1e-9)
end

local function expect(bool, message)
    if not bool then
        error(message or "assertion failed", 2)
    end
end

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error")
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

function love.load()
    local mathx = lovex.math
    local aabb = lovex.aabb
    assert(type(mathx) == "table" and type(aabb) == "table")

    -- grid settings are per-world; the module exposes no mutable defaults
    assert(aabb.cellSize == nil and aabb.largeBodyMinCells == nil and aabb.longPathMinCells == nil)
    expectError(function() aabb.newWorld({ cellSize = 0 }) end, "positive integer")

    -- vectors
    local v = mathx.Vec2(3, 4)
    assert(v.x == 3 and v.y == 4 and v:type() == "Vec2")
    assert(mathx.Vec2().x == 0 and mathx.Vec2().y == 0)
    assert(tostring(v) == "Vec2(3, 4)")
    assert(v:length() == 5 and v:lengthSquared() == 25)
    local u = mathx.Vec2(1, 2)
    assert(v:dot(u) == 11 and near(v:distance(u), math.sqrt(8)))
    assert(v:distanceSquared(u) == 8)
    local n = mathx.Vec2(0, 5):normalized()
    assert(near(n.x, 0) and near(n.y, 1))
    assert(mathx.Vec2(0, 0):normalized().x == 0)
    local l = u:lerp(v, 0.5)
    assert(l.x == 2 and l.y == 3)
    local x1, y1 = v:unpack()
    assert(x1 == 3 and y1 == 4)
    assert(mathx.Vec2(1, 0):cross(mathx.Vec2(0, 1)) == 1)

    local sum = u + v
    assert(sum.x == 4 and sum.y == 6)
    local diff = v - u
    assert(diff.x == 2 and diff.y == 2)
    local neg = -u
    assert(neg.x == -1 and neg.y == -2)
    assert((u * 3).x == 3 and (3 * u).y == 6)
    assert((u * mathx.Vec2(2, 3)).y == 6)
    assert((v / 2).x == 1.5 and (mathx.Vec2(4, 9) / mathx.Vec2(2, 3)).y == 3)
    assert(u == mathx.Vec2(1, 2) and not (u == mathx.Vec2(2, 1)))
    assert(not (u == mathx.Vec3(1, 2, 0)))
    expectError(function() u.x = "x" end)

    local m = mathx.Vec2(2, 3)
    assert(m:set(1, 2) == m)
    assert(m:add(mathx.Vec2(1, 1)) == m and m.x == 2 and m.y == 3)
    m:sub(mathx.Vec2(1, 0))
    assert(m.x == 1 and m.y == 3)
    m:scale(2)
    assert(m.x == 2 and m.y == 6)
    m:addScaled(mathx.Vec2(1, 0), 3)
    assert(m.x == 5 and m.y == 6)
    m:set(0, 5):normalize()
    assert(near(m.x, 0) and near(m.y, 1))

    local polar = mathx.polarVec2(math.pi / 2, 2)
    assert(near(polar.x, 0, 1e-12) and near(polar.y, 2, 1e-12))
    assert(near(mathx.polarVec2(0).x, 1))

    local v3 = mathx.Vec3(1, 2, 3)
    assert(v3.x == 1 and v3.y == 2 and v3.z == 3)
    local c3 = mathx.Vec3(1, 0, 0):cross(mathx.Vec3(0, 1, 0))
    assert(c3.x == 0 and c3.y == 0 and c3.z == 1)
    local v4 = mathx.Vec4(1, 2, 3, 4)
    assert(v4.w == 4 and v4:lengthSquared() == 30)
    v4.w = 0
    assert(v4.w == 0 and v4:dot(v4) == 14)

    -- AABB values
    local box = aabb.AABB(10, 20, 30, 40)
    assert(box.x == 10 and box.y == 20 and box.w == 30 and box.h == 40 and box:type() == "AABB")
    assert(aabb.AABB(mathx.Vec2(1, 2), mathx.Vec2(3, 4)).w == 3)
    assert(aabb.AABB(0, 0, -5, 4).w == 0)

    local copy = box:copy()
    copy.x = 99
    assert(box.x == 10)
    copy:set(1, 2, 3, 4)
    assert(copy.x == 1 and copy.h == 4)
    copy:setCenter(mathx.Vec2(10, 20))
    assert(copy.x == 8.5 and copy.y == 18)
    copy:setSize(mathx.Vec2(8, 4))
    assert(copy.w == 8 and copy.h == 4)
    copy:move(mathx.Vec2(1, -1))
    assert(copy.x == 9.5 and copy.y == 17)
    local bc = box:getCenter()
    assert(bc.x == 25 and bc.y == 40)
    local bs = box:getSize()
    assert(bs.x == 30 and bs.y == 40)
    assert(aabb.AABB.getCenter(box).x == 25 and aabb.AABB.getSize(box).y == 40)
    local ib = aabb.AABB(0, 0, 1, 1)
    ib:includePoint(mathx.Vec2(-2, 5))
    assert(ib.x == -2 and ib.y == 0 and ib.w == 3 and ib.h == 5)
    ib:merge(aabb.AABB(10, -10, 1, 1))
    assert(ib.x == -2 and ib.y == -10 and ib.x + ib.w == 11 and ib.y + ib.h == 5)
    expectError(function() ib.nope = 1 end)

    assert(aabb.AABB(5, 6).w == 0)
    local fp = aabb.fromPoints(mathx.Vec2(5, 6), mathx.Vec2(1, 2))
    assert(fp.x == 1 and fp.y == 2 and fp.w == 4 and fp.h == 4)
    local fc = aabb.fromCenter(mathx.Vec2(10, 10), mathx.Vec2(4, 6))
    assert(fc.x == 8 and fc.y == 7 and fc.w == 4 and fc.h == 6)

    local a = aabb.AABB(0, 0, 10, 10)
    local b = aabb.AABB(5, 5, 10, 10)
    assert(aabb.intersects(a, b))
    assert(aabb.intersects(a, aabb.AABB(10, 0, 10, 10)), "touching edges count")
    assert(not aabb.intersects(a, aabb.AABB(11, 0, 1, 1)))
    local near_box = aabb.AABB(12, 0, 2, 2)
    assert(not aabb.intersects(a, near_box))
    assert(aabb.intersects(a, near_box, 2), "expand grows the first box")
    assert(not aabb.intersects(a, near_box, 1))
    expectError(function() aabb.intersects(a, b, "wide") end, "expand must be a finite number")
    expectError(function() aabb.intersects(a, b, math.huge) end, "expand must be a finite number")

    assert(aabb.layer(0, 2) == 5 and aabb.layer() == 0)
    assert(aabb.layer(0) | aabb.layer(1, 3) == 11)
    assert(aabb.hasLayer(5, 0) and aabb.hasLayer(5, 2) and not aabb.hasLayer(5, 1))
    assert(aabb.hasLayer(-1, 31) and not aabb.hasLayer(0, 0))
    expectError(function() aabb.layer(-1) end, "0..31")
    expectError(function() aabb.layer(32) end, "0..31")
    expectError(function() aabb.layer(1.5) end, "integer")
    expectError(function() aabb.hasLayer("nope", 0) end, "mask must be an integer")
    expectError(function() aabb.hasLayer(1, -1) end, "0..31")
    assert(aabb.containsPoint(a, mathx.Vec2(0, 0)) and aabb.containsPoint(a, mathx.Vec2(10, 10)))
    assert(not aabb.containsPoint(a, mathx.Vec2(10.1, 0)))
    assert(aabb.containsBox(a, aabb.AABB(1, 1, 2, 2)) and not aabb.containsBox(a, b))
    local inter = assert(aabb.intersection(a, b))
    assert(inter.x == 5 and inter.y == 5 and inter.w == 5 and inter.h == 5)
    assert(aabb.intersection(a, aabb.AABB(10, 0, 5, 5)) == nil)
    local uni = aabb.union(a, b)
    assert(uni.x == 0 and uni.y == 0 and uni.w == 15 and uni.h == 15)
    local cp = aabb.closestPoint(a, mathx.Vec2(-4, 15))
    assert(cp.x == 0 and cp.y == 10)
    assert(aabb.distanceSquared(a, mathx.Vec2(-3, 14)) == 9 + 16)
    assert(aabb.distanceSquared(a, mathx.Vec2(5, 5)) == 0)

    -- sweep and raycast
    local t, normal = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(20, 0, 10, 10), mathx.Vec2(30, 0))
    assert(near(t, 10 / 30) and normal.x == -1 and normal.y == 0)
    assert(aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(20, 20, 10, 10), mathx.Vec2(5, 0)) == nil)
    local ov_t, ov_n = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(5, 0, 10, 10), mathx.Vec2(5, 0))
    assert(ov_t == 0 and ov_n.x == 0 and ov_n.y == 0)
    -- touching a floor and moving sideways does not collide
    assert(aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(0, 10, 50, 10), mathx.Vec2(5, 0)) == nil)
    -- pressing into the floor gives a contact at t = 0
    local fl_t, fl_n = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(0, 10, 50, 10), mathx.Vec2(0, 5))
    assert(fl_t == 0 and fl_n.x == 0 and fl_n.y == -1)
    local land_t, land_n = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(0, 20, 50, 10), mathx.Vec2(0, 10))
    assert(land_t == 1 and land_n.x == 0 and land_n.y == -1)

    local rt, rn = aabb.raycast(aabb.AABB(20, 0, 10, 10), mathx.Vec2(0, 5), mathx.Vec2(1, 0), 100)
    assert(rt == 20 and rn.x == -1 and rn.y == 0)
    assert(aabb.raycast(aabb.AABB(20, 0, 10, 10), mathx.Vec2(0, 5), mathx.Vec2(-1, 0), 100) == nil)
    assert(aabb.raycast(aabb.AABB(20, 0, 10, 10), mathx.Vec2(0, 5), mathx.Vec2(1, 0), 10) == nil)
    local in_t, in_n = aabb.raycast(aabb.AABB(0, 0, 10, 10), mathx.Vec2(5, 5), mathx.Vec2(1, 0), 1)
    assert(in_t == 0 and in_n.x == 0 and in_n.y == 0)

    -- run the same world contract against both broadphases
    local function run_world_tests(mode)
        local function nw(opts)
            opts = opts or {}
            opts.mode = mode
            return aabb.newWorld(opts)
        end

    -- world
    local WORLD, PLAYER, ENEMY, TRIGGER = 1 << 0, 1 << 1, 1 << 2, 1 << 3
    local world = nw({ cellSize = 16, largeBodyMinCells = 7, longPathMinCells = 10 })
    assert(world:getBodyCount() == 0)

    local wall = world:newBody(aabb.AABB(32, 0, 16, 16), { layer = WORLD, mask = PLAYER })
    assert(world:getBodyCount() == 1)
    local player = world:newBody(aabb.AABB(0, 2, 3, 2), { layer = PLAYER, mask = WORLD })
    assert(world:getBodyCount() == 2)
    assert(player.layer == PLAYER and player.mask == WORLD and player:isEnabled())
    local pc = player:getCenter()
    assert(near(pc.x, 1.5) and near(pc.y, 3))
    player:setCenter(mathx.Vec2(50, 60))
    local pb = player:getBox()
    assert(near(pb.x, 48.5) and near(pb.y, 59) and near(pb.w, 3) and near(pb.h, 2))
    player:setCenter(0, 0)
    pb = player:getBox()
    assert(near(pb.x, -1.5) and near(pb.y, -1))
    player:setPosition(0, 2)

    local moved, hits = world:move(player, mathx.Vec2(32, 0))
    assert(near(moved.x, 29) and moved.y == 0)
    assert(#hits == 1 and hits[1].body == wall and hits[1].normal.x == -1 and near(hits[1].time, 29 / 32))
    assert(player:getBox().x == 29)

    -- bodies from another world are rejected without scanning this world
    local foreignWorld = nw({ cellSize = 16 })
    local foreignBody = foreignWorld:newBody(aabb.AABB(0, 0, 10, 10), { layer = PLAYER })
    expectError(function() world:move(foreignBody, mathx.Vec2(1, 0)) end, "another World")
    expectError(function() world:remove(foreignBody) end, "another World")

    -- body:query sweeps without moving and reports contact details
    local qworld = nw({ cellSize = 16 })
    local qplayer = qworld:newBody(aabb.AABB(0, 0, 10, 10), { layer = PLAYER, mask = WORLD })
    local qwall = qworld:newBody(aabb.AABB(30, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    local qcloud = qworld:newBody(aabb.AABB(5, 0, 10, 10), { layer = TRIGGER, mask = PLAYER })

    local qhits = qplayer:query(mathx.Vec2(40, 0))
    assert(#qhits == 1)
    local qhit = qhits[1]
    assert(qhit.body == qwall and near(qhit.time, 0.5))
    assert(qhit.normal.x == -1 and qhit.normal.y == 0)
    assert(qhit.position.x == 20 and qhit.position.y == 0 and not qhit.intersect)
    assert(qplayer:getBox().x == 0, "query must not move the body")

    local withTrigger = qplayer:query(mathx.Vec2(40, 0), TRIGGER | WORLD)
    assert(#withTrigger == 2)
    assert(withTrigger[1].body == qcloud and withTrigger[1].intersect)
    assert(withTrigger[2].body == qwall)

    qplayer:setEnabled(false)
    assert(#qplayer:query(mathx.Vec2(40, 0)) == 0)
    qplayer:setEnabled(true)

    -- default move stops at the first contact; sliding is opt-in
    local floor = world:newBody(aabb.AABB(0, 100, 200, 10), { layer = WORLD, mask = PLAYER })
    assert(floor.layer == WORLD)
    local body = world:newBody(aabb.AABB(0, 0, 10, 10), { layer = PLAYER, mask = WORLD })
    local stopped, stopHits = world:move(body, mathx.Vec2(20, 100))
    assert(stopHits and #stopHits == 1 and near(stopped.x, 18) and near(stopped.y, 90))
    assert(near(stopHits[1].time, 0.9) and stopHits[1].normal.x == 0 and stopHits[1].normal.y == -1)

    body:setPosition(0, 0)
    local smoved, shits = world:move(body, mathx.Vec2(20, 100), { slide = true })
    assert(shits and #shits >= 1 and near(smoved.y, 90) and near(smoved.x, 20))

    -- diagonal contact with a wall: no slide stops at the wall, slide keeps the tangential part
    local slideWorld = nw({ cellSize = 16 })
    slideWorld:newBody(aabb.AABB(50, 0, 10, 50), { layer = WORLD, mask = PLAYER })
    local slider = slideWorld:newBody(aabb.AABB(0, 0, 10, 10), { layer = PLAYER, mask = WORLD })
    local diagStopped, diagHits = slideWorld:move(slider, mathx.Vec2(60, 30))
    assert(diagHits and #diagHits == 1 and near(diagStopped.x, 40) and near(diagStopped.y, 20))

    slider:setPosition(0, 0)
    local diagSlid, diagSlideHits = slideWorld:move(slider, mathx.Vec2(60, 30), { slide = true })
    assert(diagSlideHits and #diagSlideHits >= 1 and near(diagSlid.x, 40) and near(diagSlid.y, 30))

    expectError(function() world:move(body, mathx.Vec2(1, 0), 5) end, "options must be a table")
    expectError(function() world:move(body, mathx.Vec2(1, 0), { nope = true }) end, "unknown world:move setting")
    expectError(function() world:move(body, mathx.Vec2(1, 0), { slide = "yes" }) end, "boolean")

    -- layers and masks are symmetric
    local enemy = world:newBody(aabb.AABB(100, 40, 10, 10), { layer = ENEMY, mask = PLAYER })
    local ghost = world:newBody(aabb.AABB(0, 40, 5, 5), { layer = PLAYER, mask = WORLD })
    local gmove, ghits = world:move(ghost, mathx.Vec2(100, 0))
    assert(ghits == nil and near(gmove.x, 100), "player without ENEMY in mask passes through")
    ghost:setPosition(0, 40)
    ghost.mask = WORLD | ENEMY
    local gmove2, ghits2 = world:move(ghost, mathx.Vec2(100, 0))
    assert(ghits2 and #ghits2 == 1 and near(gmove2.x, 95), "mutual mask stops the move")
    assert(enemy:isDestroyed() == false)

    -- query respects layers, masks and enabled
    local trigger = world:newBody(aabb.AABB(0, 0, 50, 50), { layer = TRIGGER, mask = 0 })
    local found = world:query(aabb.AABB(0, 0, 50, 50))
    local seen = {}
    for _, b in ipairs(found) do seen[b] = true end
    assert(seen[wall] and seen[player] and seen[trigger] and not seen[enemy])
    local onlyTrigger = world:query(aabb.AABB(0, 0, 50, 50), TRIGGER)
    assert(#onlyTrigger == 1 and onlyTrigger[1] == trigger)
    trigger:setEnabled(false)
    assert(#world:query(aabb.AABB(0, 0, 50, 50), TRIGGER) == 0)
    trigger:setEnabled(true)
    assert(#world:query(aabb.AABB(0, 0, 50, 50), TRIGGER) == 1)

    -- large body sits in the large list and still collides
    local big = world:newBody(aabb.AABB(0, 300, 500, 10), { layer = WORLD, mask = PLAYER })
    local drop = world:newBody(aabb.AABB(10, 250, 4, 4), { layer = PLAYER, mask = WORLD })
    local dmoved, dhits = world:move(drop, mathx.Vec2(0, 100))
    assert(dhits and #dhits == 1 and dhits[1].body == big and near(dmoved.y, 46))

    -- long paths fall back to scanning every body
    local far = nw({ cellSize = 16, longPathMinCells = 4 })
    local farWall = far:newBody(aabb.AABB(3000, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    local rover = far:newBody(aabb.AABB(0, 0, 2, 2), { layer = PLAYER, mask = WORLD })
    local fmoved, fhits = far:move(rover, mathx.Vec2(4000, 0))
    assert(fhits and fhits[1].body == farWall and near(fmoved.x, 2998))

    -- raycast returns the nearest matching body
    local rayWorld = nw({ cellSize = 16 })
    local nearBody = rayWorld:newBody(aabb.AABB(50, 0, 10, 10), { layer = ENEMY })
    local farBody = rayWorld:newBody(aabb.AABB(150, 0, 10, 10), { layer = ENEMY })
    local wallBody = rayWorld:newBody(aabb.AABB(10, 0, 10, 10), { layer = WORLD })
    local hitBody, hitNormal, hitTime = rayWorld:raycast(mathx.Vec2(0, 5), mathx.Vec2(1, 0), 1000)
    assert(hitBody == wallBody and hitNormal.x == -1 and hitTime == 10)
    local enemyHit, enemyNormal, enemyTime = rayWorld:raycast(mathx.Vec2(0, 5), mathx.Vec2(1, 0), 1000, ENEMY)
    assert(enemyHit == nearBody and enemyNormal.x == -1 and enemyTime == 50)
    assert(rayWorld:raycast(mathx.Vec2(0, 5), mathx.Vec2(1, 0), 5) == nil)
    assert(rayWorld:raycast(mathx.Vec2(0, 5), mathx.Vec2(1, 0), 1000, TRIGGER) == nil)

    -- userdata field, destroy and remove
    local marker = { tag = "player" }
    player.userdata = marker
    assert(player.userdata == marker)
    player.userdata = nil
    assert(player.userdata == nil)

    local count = world:getBodyCount()
    enemy:destroy()
    assert(enemy:isDestroyed() and world:getBodyCount() == count - 1)
    expectError(function() enemy:getBox() end, "destroyed")
    world:remove(ghost)
    assert(ghost:isDestroyed())
    expectError(function() world:remove(ghost) end, "destroyed")
    world:clear()
    assert(world:getBodyCount() == 0 and wall:isDestroyed())

    -- starting an overlap reports time 0 with a zero normal and does not move the body
    local ovWorld = nw({ cellSize = 16 })
    local ovA = ovWorld:newBody(aabb.AABB(0, 0, 10, 10), { layer = PLAYER, mask = WORLD })
    ovWorld:newBody(aabb.AABB(5, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    local ovMoved, ovHits = ovWorld:move(ovA, mathx.Vec2(20, 0))
    assert(ovMoved.x == 0 and ovHits and #ovHits == 1)
    assert(ovHits[1].time == 0 and ovHits[1].normal.x == 0 and ovHits[1].normal.y == 0)

    -- a disabled body still moves but collides with nothing
    local disWorld = nw({ cellSize = 16 })
    local disMover = disWorld:newBody(aabb.AABB(0, 0, 5, 5), { layer = PLAYER, mask = WORLD })
    disWorld:newBody(aabb.AABB(10, 0, 5, 5), { layer = WORLD, mask = PLAYER })
    disMover:setEnabled(false)
    local disMoved, disHits = disWorld:move(disMover, mathx.Vec2(20, 0))
    assert(disHits == nil and near(disMoved.x, 20))
    assert(#disWorld:query(aabb.AABB(0, 0, 100, 100), PLAYER) == 0)
    disMover:setEnabled(true)
    assert(#disWorld:query(aabb.AABB(0, 0, 100, 100), PLAYER) == 1)

    -- omitted grid settings use the built-in defaults
    local defaultWorld = nw()
    defaultWorld:newBody(aabb.AABB(0, 0, 32, 32))
    assert(defaultWorld:getBodyCount() == 1)

    -- setBox replaces position and size and reindexes
    local boxWorld = nw({ cellSize = 16 })
    local boxBody = boxWorld:newBody(aabb.AABB(0, 0, 4, 4))
    boxBody:setBox(aabb.AABB(50, 50, 8, 6))
    local gotBox = boxBody:getBox()
    assert(gotBox.x == 50 and gotBox.y == 50 and gotBox.w == 8 and gotBox.h == 6)
    assert(#boxWorld:query(aabb.AABB(50, 50, 8, 6), 1) == 1)
    assert(#boxWorld:query(aabb.AABB(0, 0, 4, 4), 1) == 0)

    -- static method form on the constructor tables
    local sv, su = mathx.Vec2(2, 3), mathx.Vec2(1, 1)
    assert(mathx.Vec2.addScaled(sv, su, 2) == sv and sv.x == 4 and sv.y == 5)
    local movedBox = aabb.AABB(1, 2, 3, 4)
    assert(aabb.AABB.move(movedBox, mathx.Vec2(10, 20)) == movedBox)
    assert(movedBox.x == 11 and movedBox.y == 22)

    -- changing the box reindexes the body
    local small = nw({ cellSize = 16 })
    local mover = small:newBody(aabb.AABB(0, 0, 4, 4))
    small:newBody(aabb.AABB(100, 0, 4, 4))
    assert(#small:query(aabb.AABB(0, 0, 4, 4)) == 1)
    mover:setPosition(100, 0)
    local afterMove = small:query(aabb.AABB(100, 0, 4, 4))
    assert(#afterMove == 2)

    -- debugDraw renders broadphase bounds, enabled/disabled boxes, honours a
    -- transform, and leaves the graphics colour untouched
    local dcWorld = nw({ cellSize = 16, largeBodyMinCells = 2 })
    dcWorld:newBody(aabb.AABB(2, 2, 8, 8))
    local disabled = dcWorld:newBody(aabb.AABB(20, 2, 8, 8))
    disabled:setEnabled(false)
    dcWorld:newBody(aabb.AABB(0, 40, 60, 8))
    local canvas = love.graphics.newCanvas(64, 64)
    local function litCount(fn)
        love.graphics.setCanvas(canvas)
        love.graphics.clear(0, 0, 0, 0)
        fn()
        love.graphics.setCanvas()
        local image = love.graphics.readbackTexture(canvas)
        local count = 0
        for y = 0, 63 do
            for x = 0, 63 do
                local _, _, _, a = image:getPixel(x, y)
                if a > 0 then count = count + 1 end
            end
        end
        return count
    end
    love.graphics.setColor(0.25, 0.5, 0.75, 1)
    local colourBefore = {love.graphics.getColor()}
    assert(litCount(function() dcWorld:debugDraw() end) > 0, "debugDraw drew nothing")
    assert(litCount(function() dcWorld:debugDraw(love.math.newTransform(10, 10)) end) > 0, "debugDraw with transform drew nothing")
    assert(litCount(function()
        dcWorld:debugDraw(nil, {
            grid = {1, 0, 0, 1},
            enabled = {0, 1, 0, 1},
            disabled = {0, 0, 1, 1},
            large = {1, 1, 0, 1},
            largeDisabled = {0.5, 0.25, 0, 1},
        })
    end) > 0, "debugDraw with colours drew nothing")
    assert(litCount(function() dcWorld:debugDraw({ enabled = {1, 1, 1, 1} }) end) > 0, "debugDraw colours-only form drew nothing")
    local colourAfter = {love.graphics.getColor()}
    for i = 1, 4 do assert(colourBefore[i] == colourAfter[i], "debugDraw changed the colour") end


    end

    run_world_tests("grid")
    run_world_tests("bvh")
    expectError(function() aabb.newWorld("nope") end, "grid")
    expectError(function() aabb.newWorld({ mode = 1 }) end, "grid")

    print("LOVEX_AABB_TEST_OK")
    love.event.quit()
end
