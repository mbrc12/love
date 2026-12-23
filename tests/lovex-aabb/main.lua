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

    -- pure sweep: closed earliest intersection with rich contact data
    local t, normal, ox, oy, started = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(20, 0, 10, 10), mathx.Vec2(30, 0))
    assert(near(t, 10 / 30) and normal.x == -1 and normal.y == 0)
    assert(ox == 0 and oy == 10 and not started)
    assert(aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(20, 20, 10, 10), mathx.Vec2(5, 0)) == nil)

    -- true overlap at t = 0 has both overlaps and no unique normal
    local ov_t, ov_n, ov_ox, ov_oy, ov_started = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(5, 0, 10, 10), mathx.Vec2(5, 0))
    assert(ov_t == 0 and ov_n == nil and ov_ox == 5 and ov_oy == 10 and ov_started)

    -- touching a floor and moving sideways is a t = 0 support contact, not a miss
    local touch_t, touch_n, touch_ox, touch_oy, touch_started = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(0, 10, 50, 10), mathx.Vec2(5, 0))
    assert(touch_t == 0 and touch_n.x == 0 and touch_n.y == -1)
    assert(touch_ox == 10 and touch_oy == 0 and not touch_started)

    -- pressing into the floor gives a contact at t = 0
    local fl_t, fl_n, fl_ox, fl_oy = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(0, 10, 50, 10), mathx.Vec2(0, 5))
    assert(fl_t == 0 and fl_n.x == 0 and fl_n.y == -1 and fl_ox == 10 and fl_oy == 0)
    local land_t, land_n, land_ox, land_oy = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(0, 20, 50, 10), mathx.Vec2(0, 10))
    assert(land_t == 1 and land_n.x == 0 and land_n.y == -1 and land_ox == 10 and land_oy == 0)

    -- exact corner contacts have no face normal
    local corner_t, corner_n, corner_ox, corner_oy = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(20, 20, 10, 10), mathx.Vec2(20, 20))
    assert(near(corner_t, 0.5) and corner_n == nil and corner_ox == 0 and corner_oy == 0)
    local startCorner_t, startCorner_n, startCorner_ox, startCorner_oy = aabb.sweep(aabb.AABB(0, 0, 10, 10), aabb.AABB(10, 10, 10, 10), mathx.Vec2(1, 1))
    assert(startCorner_t == 0 and startCorner_n == nil and startCorner_ox == 0 and startCorner_oy == 0)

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

    -- non-mutating swept query for one body against the world
    local whits = player:sweep(mathx.Vec2(32, 0))
    assert(#whits == 1)
    local wallHit = whits[1]
    assert(wallHit.body == wall and near(wallHit.time, 29 / 32))
    assert(wallHit.normal.x == -1 and wallHit.normal.y == 0)
    assert(wallHit.overlapX == 0 and wallHit.overlapY == 2 and not wallHit.startedOverlapping)
    assert(near(wallHit.overlapMinX, 32) and near(wallHit.overlapMaxX, 32))
    assert(wallHit.overlapMinY == 2 and wallHit.overlapMaxY == 4)
    assert(near(wallHit.position.x, 29) and wallHit.position.y == 2)
    assert(player:getBox().x == 0, "sweep must not move the body")

    -- stateless world sweep does not create or retain a moving body
    local countBeforeSweep = world:getBodyCount()
    local boxHits = world:sweep(aabb.AABB(0, 2, 3, 2), mathx.Vec2(32, 0), WORLD)
    assert(#boxHits == 1 and boxHits[1].body == wall)
    assert(near(boxHits[1].time, 29 / 32) and boxHits[1].normal.x == -1)
    assert(boxHits[1].overlapX == 0 and boxHits[1].overlapY == 2)
    assert(near(boxHits[1].position.x, 29) and boxHits[1].position.y == 2)
    assert(world:getBodyCount() == countBeforeSweep, "world:sweep must not insert a body")

    -- bodies from another world are rejected by mutation APIs
    local foreignWorld = nw({ cellSize = 16 })
    local foreignBody = foreignWorld:newBody(aabb.AABB(0, 0, 10, 10), { layer = PLAYER })
    expectError(function() world:remove(foreignBody) end, "another World")
    expectError(function() world:move(player, mathx.Vec2(1, 0)) end, "move")

    -- body:sweep reports overlaps and supports multiple simultaneous hits
    local qworld = nw({ cellSize = 16 })
    local qplayer = qworld:newBody(aabb.AABB(0, 0, 10, 10), { layer = PLAYER, mask = WORLD })
    local qwall = qworld:newBody(aabb.AABB(30, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    local qcloud = qworld:newBody(aabb.AABB(5, 0, 10, 10), { layer = TRIGGER, mask = PLAYER })

    local qhits = qplayer:sweep(mathx.Vec2(40, 0))
    assert(#qhits == 1)
    local qhit = qhits[1]
    assert(qhit.body == qwall and near(qhit.time, 0.5))
    assert(qhit.normal.x == -1 and qhit.normal.y == 0)
    assert(qhit.position.x == 20 and qhit.position.y == 0)
    assert(qhit.overlapX == 0 and qhit.overlapY == 10 and not qhit.startedOverlapping)
    assert(qhit.overlapMinX == 30 and qhit.overlapMaxX == 30)
    assert(qhit.overlapMinY == 0 and qhit.overlapMaxY == 10)
    assert(qplayer:getBox().x == 0, "sweep must not move the body")

    local withTrigger = qplayer:sweep(mathx.Vec2(40, 0), TRIGGER | WORLD)
    assert(#withTrigger == 2)
    assert(withTrigger[1].body == qcloud and withTrigger[1].time == 0)
    assert(withTrigger[1].normal == nil and withTrigger[1].startedOverlapping)
    assert(withTrigger[1].overlapX == 5 and withTrigger[1].overlapY == 10)
    assert(withTrigger[1].overlapMinX == 5 and withTrigger[1].overlapMaxX == 10)
    assert(withTrigger[1].overlapMinY == 0 and withTrigger[1].overlapMaxY == 10)
    assert(withTrigger[2].body == qwall and near(withTrigger[2].time, 0.5))

    local boxSweep = qworld:sweep(aabb.AABB(0, 0, 10, 10), mathx.Vec2(40, 0), TRIGGER | WORLD)
    assert(#boxSweep == 2)
    assert(boxSweep[1].body == qcloud and boxSweep[1].time == 0 and boxSweep[1].startedOverlapping)
    assert(boxSweep[2].body == qwall and near(boxSweep[2].time, 0.5))
    qcloud:setEnabled(false)
    local withoutCloud = qworld:sweep(aabb.AABB(0, 0, 10, 10), mathx.Vec2(40, 0), TRIGGER | WORLD)
    assert(#withoutCloud == 1 and withoutCloud[1].body == qwall)
    qcloud:setEnabled(true)

    qplayer:setEnabled(false)
    assert(#qplayer:sweep(mathx.Vec2(40, 0)) == 0)
    qplayer:setEnabled(true)

    -- seam case: resting flush on box 1 and sliding toward box 2.
    -- Box 1 is a support face; box 2 is only a corner touch with no normal.
    local seamWorld = nw({ cellSize = 16 })
    seamWorld:newBody(aabb.AABB(0, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    local seamBox2 = seamWorld:newBody(aabb.AABB(10, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    local seamBody = seamWorld:newBody(aabb.AABB(0, -10, 10, 10), { layer = PLAYER, mask = WORLD })
    local seamHits = seamBody:sweep(mathx.Vec2(15, 1))
    assert(#seamHits == 2)
    assert(seamHits[1].normal.x == 0 and seamHits[1].normal.y == -1)
    assert(seamHits[1].overlapX == 10 and seamHits[1].overlapY == 0)
    assert(seamHits[1].overlapMinX == 0 and seamHits[1].overlapMaxX == 10)
    assert(seamHits[1].overlapMinY == 0 and seamHits[1].overlapMaxY == 0)
    assert(seamHits[2].body == seamBox2 and seamHits[2].normal == nil)
    assert(seamHits[2].time == 0 and seamHits[2].overlapX == 0 and seamHits[2].overlapY == 0)
    assert(seamHits[2].overlapMinX == 10 and seamHits[2].overlapMaxX == 10)
    assert(seamHits[2].overlapMinY == 0 and seamHits[2].overlapMaxY == 0)

    local seamMerged = aabb.mergeEarliest(seamHits)
    assert(seamMerged.time == 0 and seamMerged.commonNormal == nil)
    assert(seamMerged.overlapX == 10 and seamMerged.overlapY == 0)
    assert(#seamMerged.hits == 2 and not seamMerged.startedOverlapping)

    -- corner contact: zero-length intervals equal the corner coordinate
    local cornerWorld = nw({ cellSize = 16 })
    cornerWorld:newBody(aabb.AABB(20, 20, 10, 10), { layer = WORLD, mask = PLAYER })
    local cornerBody = cornerWorld:newBody(aabb.AABB(0, 0, 10, 10), { layer = PLAYER, mask = WORLD })
    local cornerHits = cornerBody:sweep(mathx.Vec2(20, 20))
    assert(#cornerHits == 1 and near(cornerHits[1].time, 0.5))
    assert(cornerHits[1].normal == nil and not cornerHits[1].startedOverlapping)
    assert(cornerHits[1].overlapX == 0 and cornerHits[1].overlapY == 0)
    assert(cornerHits[1].overlapMinX == 20 and cornerHits[1].overlapMaxX == 20)
    assert(cornerHits[1].overlapMinY == 20 and cornerHits[1].overlapMaxY == 20)

    -- falling onto two adjacent floor tiles: simultaneous equal normals
    local twinWorld = nw({ cellSize = 16 })
    twinWorld:newBody(aabb.AABB(0, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    twinWorld:newBody(aabb.AABB(10, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    local twinBody = twinWorld:newBody(aabb.AABB(5, -20, 10, 10), { layer = PLAYER, mask = WORLD })
    local twinHits = twinBody:sweep(mathx.Vec2(0, 20))
    assert(#twinHits == 2)
    assert(near(twinHits[1].time, 0.5) and near(twinHits[2].time, 0.5))
    assert(twinHits[1].normal.x == 0 and twinHits[1].normal.y == -1)
    assert(twinHits[2].normal.x == 0 and twinHits[2].normal.y == -1)
    assert(twinHits[1].overlapX == 5 and twinHits[1].overlapY == 0)
    assert(twinHits[1].overlapMinX == 5 and twinHits[1].overlapMaxX == 10)
    assert(twinHits[1].overlapMinY == 0 and twinHits[1].overlapMaxY == 0)
    assert(twinHits[2].overlapX == 5 and twinHits[2].overlapY == 0)
    assert(twinHits[2].overlapMinX == 10 and twinHits[2].overlapMaxX == 15)
    assert(twinHits[2].overlapMinY == 0 and twinHits[2].overlapMaxY == 0)
    local twinMerged = aabb.mergeEarliest(twinHits)
    assert(near(twinMerged.time, 0.5))
    assert(twinMerged.commonNormal.x == 0 and twinMerged.commonNormal.y == -1)
    assert(twinMerged.overlapX == 10 and twinMerged.overlapY == 0 and #twinMerged.hits == 2)
    assert(twinMerged.position.x == 5 and near(twinMerged.position.y, -10))

    -- mergeEarliest: grouping delta, override, common normals and validation
    local p0 = mathx.Vec2(1, 2)
    local function sh(time, normal, ox, oy, started)
        return {
            body = nil,
            time = time,
            normal = normal,
            position = mathx.Vec2(p0.x + time * 10, p0.y),
            overlapX = ox or 0,
            overlapY = oy or 0,
            startedOverlapping = started or false,
        }
    end
    assert(aabb.mergeEarliest({}) == nil)
    local merged = aabb.mergeEarliest({
        sh(0.5, mathx.Vec2(1, 0), 2, 10),
        sh(0.5 + 1e-10, mathx.Vec2(1, 0), 4, 3, true),
        sh(0.6, mathx.Vec2(0, -1), 9, 9),
    })
    assert(near(merged.time, 0.5) and #merged.hits == 2)
    assert(merged.commonNormal.x == 1 and merged.commonNormal.y == 0)
    assert(merged.overlapX == 6 and merged.overlapY == 13 and merged.startedOverlapping)
    assert(near(merged.position.x, 6) and merged.position.y == 2)
    local mergedExact = aabb.mergeEarliest({
        sh(0.5, mathx.Vec2(1, 0)),
        sh(0.5 + 1e-10, mathx.Vec2(1, 0)),
    }, 0)
    assert(#mergedExact.hits == 1)
    local mergedWide = aabb.mergeEarliest({
        sh(0.5, mathx.Vec2(1, 0)),
        sh(0.6, mathx.Vec2(0, -1)),
    }, 0.2)
    assert(#mergedWide.hits == 2 and mergedWide.commonNormal == nil)

    expectError(function() aabb.mergeEarliest("x") end, "table")
    expectError(function() aabb.mergeEarliest({ sh(0.5, mathx.Vec2(1, 0)) }, -1) end, "timeDelta")
    expectError(function() aabb.mergeEarliest({ sh(0.5, mathx.Vec2(1, 0)) }, math.huge) end, "timeDelta")
    expectError(function() aabb.mergeEarliest({ 5 }) end, "SweepHit")
    expectError(function() aabb.mergeEarliest({ { time = 0.5 } }) end, "overlapX")

    expectError(function()
        local h = sh(0.5, nil)
        h.position = 5
        aabb.mergeEarliest({ h })
    end, "position")
    expectError(function() aabb.mergeEarliest({ sh(0.5, 5) }) end, "normal")

    -- large body query
    local big = world:newBody(aabb.AABB(0, 300, 500, 10), { layer = WORLD, mask = PLAYER })
    local drop = world:newBody(aabb.AABB(10, 250, 4, 4), { layer = PLAYER, mask = WORLD })
    local dropHits = drop:sweep(mathx.Vec2(0, 100))
    assert(#dropHits == 1 and dropHits[1].body == big and near(dropHits[1].time, 46 / 100))
    assert(dropHits[1].normal.y == -1 and dropHits[1].overlapX == 4 and dropHits[1].overlapY == 0)
    assert(dropHits[1].overlapMinX == 10 and dropHits[1].overlapMaxX == 14)
    assert(dropHits[1].overlapMinY == 300 and dropHits[1].overlapMaxY == 300)

    -- long paths fall back to scanning every body
    local far = nw({ cellSize = 16, longPathMinCells = 4 })
    local farWall = far:newBody(aabb.AABB(3000, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    local rover = far:newBody(aabb.AABB(0, 0, 2, 2), { layer = PLAYER, mask = WORLD })
    local farHits = rover:sweep(mathx.Vec2(4000, 0))
    assert(#farHits == 1 and farHits[1].body == farWall and near(farHits[1].time, 2998 / 4000))

    -- layer filtering uses the moving mask against other bodies' layers
    local enemy = world:newBody(aabb.AABB(100, 40, 10, 10), { layer = ENEMY, mask = PLAYER })
    local ghost = world:newBody(aabb.AABB(0, 40, 5, 5), { layer = PLAYER, mask = WORLD })
    assert(#ghost:sweep(mathx.Vec2(100, 0)) == 0, "player without ENEMY in mask skips it")
    ghost.mask = WORLD | ENEMY
    local ghostHits = ghost:sweep(mathx.Vec2(100, 0))
    assert(#ghostHits == 1 and ghostHits[1].body == enemy and near(ghostHits[1].time, 95 / 100))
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

    -- starting an overlap reports both overlaps and no unique normal, without moving
    local ovWorld = nw({ cellSize = 16 })
    local ovA = ovWorld:newBody(aabb.AABB(0, 0, 10, 10), { layer = PLAYER, mask = WORLD })
    local ovB = ovWorld:newBody(aabb.AABB(5, 0, 10, 10), { layer = WORLD, mask = PLAYER })
    local ovHits = ovA:sweep(mathx.Vec2(20, 0))
    assert(#ovHits == 1 and ovHits[1].body == ovB)
    assert(ovHits[1].time == 0 and ovHits[1].normal == nil)
    assert(ovHits[1].startedOverlapping and ovHits[1].overlapX == 5 and ovHits[1].overlapY == 10)
    assert(ovHits[1].overlapMinX == 5 and ovHits[1].overlapMaxX == 10)
    assert(ovHits[1].overlapMinY == 0 and ovHits[1].overlapMaxY == 10)
    assert(ovA:getBox().x == 0 and ovA:getBox().y == 0)

    -- disabled querying body or disabled targets are excluded
    local disWorld = nw({ cellSize = 16 })
    local disMover = disWorld:newBody(aabb.AABB(0, 0, 5, 5), { layer = PLAYER, mask = WORLD })
    local disTarget = disWorld:newBody(aabb.AABB(10, 0, 5, 5), { layer = WORLD, mask = PLAYER })
    disMover:setEnabled(false)
    assert(#disMover:sweep(mathx.Vec2(20, 0)) == 0)
    assert(#disWorld:query(aabb.AABB(0, 0, 100, 100), PLAYER) == 0)
    disMover:setEnabled(true)
    assert(#disWorld:query(aabb.AABB(0, 0, 100, 100), PLAYER) == 1)
    disTarget:setEnabled(false)
    assert(#disMover:sweep(mathx.Vec2(20, 0)) == 0)
    disTarget:setEnabled(true)
    assert(#disMover:sweep(mathx.Vec2(20, 0)) == 1)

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
