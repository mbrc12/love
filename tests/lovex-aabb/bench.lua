-- Compares the grid and BVH broadphases with identical bodies and operations.
-- Run with: ./build/love --quit-on-error tests/lovex-aabb/bench.lua

local aabb = lovex.aabb
local Vec2 = lovex.math.Vec2
local CELL_SIZE = 64
local SEED = 987654321

local seed = SEED
local function random()
    seed = (seed * 1103515245 + 12345) % 2147483648
    return seed / 2147483648
end

local function randomInt(min, max)
    return min + math.floor(random() * (max - min + 1))
end

local function now()
    return love.timer.getTime()
end

local function bench(label, fn, reps)
    local best = math.huge
    for _ = 1, reps or 3 do
        local start = now()
        fn()
        local elapsed = now() - start
        if elapsed < best then
            best = elapsed
        end
    end
    print(("%-28s %8.3f ms"):format(label, best * 1000))
end

local function build(mode, count)
    seed = SEED
    local world = aabb.newWorld({ mode = mode, cellSize = CELL_SIZE })
    local bodies = {}
    for i = 1, count do
        local w, h = randomInt(4, 40), randomInt(4, 40)
        local x, y = randomInt(-5000, 5000), randomInt(-5000, 5000)
        bodies[i] = world:newBody(aabb.AABB(x, y, w, h), { layer = 1, mask = 0xFF })
    end
    return world, bodies
end

local function run(mode, count)
    local start = now()
    local world, bodies = build(mode, count)
    local build_time = now() - start
    print(("\n%s, %d bodies, build %.3f ms"):format(mode, count, build_time * 1000))

    world:query(aabb.AABB(0, 0, 128, 128), 1)
    world:raycast(Vec2(0, 0), Vec2(1, 0.3), 1000, 1)

    bench("query 5k", function()
        for _ = 1, 5000 do
            local x, y = randomInt(-5000, 5000), randomInt(-5000, 5000)
            world:query(aabb.AABB(x, y, 128, 128), 1)
        end
    end)

    bench("ray 5k", function()
        for _ = 1, 5000 do
            local ox, oy = randomInt(-5000, -3000), randomInt(-3000, 3000)
            local dx, dy = randomInt(1, 10), randomInt(-6, 6)
            world:raycast(Vec2(ox, oy), Vec2(dx, dy), 12000, 1)
        end
    end)

    bench("small moves 3k", function()
        for _ = 1, 3000 do
            local body = bodies[randomInt(1, count)]
            world:move(body, Vec2(randomInt(-8, 8), randomInt(-8, 8)))
        end
    end)

    bench("long diagonals 300", function()
        for _ = 1, 300 do
            local body = bodies[randomInt(1, count)]
            local dx = randomInt(500, 1500)
            local dy = (random() < 0.5 and -1 or 1) * dx
            world:move(body, Vec2(dx, dy))
        end
    end)
end

function love.load()
    for _, count in ipairs({ 2000, 10000 }) do
        for _, mode in ipairs({ "grid", "bvh" }) do
            run(mode, count)
        end
    end
    print("\nLOVEX_AABB_BENCH_OK")
    love.event.quit()
end
