-- Smoke test for a LÖVE 12 build. Runs on desktop and in the web builder.
-- No dependencies on purpose, so a broken engine shows up as a black window.

local t = 0
local lines = {}

local function fillLines()
    local w, h = love.graphics.getDimensions()
    local major, minor, rev, codename = love.getVersion()

    local renderer = "unknown"
    local ok, name, version = pcall(love.graphics.getRendererInfo)
    if ok and name then
        renderer = version and (name .. " " .. version) or name
    end

    lines = {
        ("LÖVE %d.%d.%d (%s)"):format(major, minor, rev, tostring(codename)),
        ("platform: %s  /  %s"):format(love.system.getOS(), jit and jit.version or _VERSION),
        ("window: %dx%d @ %.2f dpi"):format(w, h, love.window.getDPIScale()),
        ("renderer: %s"):format(renderer),
        ("timer: %.3f s"):format(love.timer.getTime()),
        ("fps: %d"):format(love.timer.getFPS()),
        ("thread module: %s"):format(love.thread and "present" or "absent"),
    }
end

function love.load()
    love.graphics.setBackgroundColor(0.09, 0.10, 0.13)
    fillLines()

    -- LOVE2D_SMOKE=1 renders one frame, reports pixel statistics and quits.
    -- Used by smoke-test.sh to prove a build draws without opening a window for long.
    if os.getenv("LOVE2D_SMOKE") then smokeIn = 0.5 end
end

function love.update(dt)
    t = t + dt
    if math.floor(t * 2) ~= math.floor((t - dt) * 2) then
        fillLines()
    end

    if smokeIn then
        smokeIn = smokeIn - dt
        if smokeIn <= 0 then
            smokeIn = nil
            love.graphics.captureScreenshot(function(imageData)
                local pixels = imageData:getString()
                local sum, lit, count = 0, 0, 0
                for i = 1, #pixels, 4 * 97 do
                    local v = pixels:byte(i) + pixels:byte(i + 1) + pixels:byte(i + 2)
                    sum = sum + v
                    if v > 40 then lit = lit + 1 end
                    count = count + 1
                end
                print(("SMOKE mean=%.1f lit=%.2f"):format(sum / count / 3, lit / count))
                love.event.quit()
            end)
        end
    end
end

function love.draw()
    local w, h = love.graphics.getDimensions()

    -- Moving box: proves the frame loop and the GPU are alive.
    local x = (w - 120) * 0.5 + math.sin(t * 1.5) * (w * 0.3)
    love.graphics.setColor(0.36, 0.76, 1.0, 1.0)
    love.graphics.rectangle("fill", x, h * 0.12, 120, 80, 8, 8)

    love.graphics.setColor(0.92, 0.93, 0.96, 1.0)
    love.graphics.printf(lines, 40, h * 0.4, w - 80, "left")

    love.graphics.setColor(0.55, 0.58, 0.65, 1.0)
    love.graphics.print("esc quits · resize the window · drop a .love file to run it",
        40, h - 48)
end

function love.keypressed(key)
    if key == "escape" then
        love.event.quit()
    end
end
