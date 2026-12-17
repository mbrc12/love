local Config = require("widgets.particles.config")

local Preview = {}
Preview.__index = Preview

local defaultImage = nil
local defaultWidth, defaultHeight = 16, 16

local function getDefaultImage()
    if defaultImage then
        return defaultImage, defaultWidth, defaultHeight
    end

    local ok, image = pcall(function()
        local widgets = require("love.widgets")
        local bytes = widgets.read("particles", "assets/default.png")
        local fileData = love.filesystem.newFileData(bytes, "default.png")
        local imageData = love.image.newImageData(fileData)
        return love.graphics.newImage(imageData)
    end)

    if not ok or not image then
        error("particle widget default sprite asset is missing: " .. tostring(image))
    end
    local width, height = image:getDimensions()
    defaultWidth, defaultHeight = math.floor(width + 0.5), math.floor(height + 0.5)

    defaultImage = image
    return defaultImage, defaultWidth, defaultHeight
end

function Preview.new()
    local self = setmetatable({
        image = nil,
        ownsImage = false,
        imageKey = nil,
        failedKey = nil,
        appliedKey = nil,
        info = { ok = false, error = "no texture loaded" },
        system = nil,
        rebuildKey = nil,
        paused = false,
        timeScale = 1,
        error = nil,
        centerX = nil,
        centerY = nil,
        background = "dark",
    }, Preview)
    return self
end

local function texturePathValid(path)
    return type(path) == "string" and path ~= "" and not path:match("^%s*$")
end

--- Resolve the current config's texture without discarding the last valid preview.
function Preview:resolveTexture(cfg)
    if cfg.builtin then
        local image, width, height = getDefaultImage()
        return image, width, height, nil
    end

    if not texturePathValid(cfg.texture) then
        return nil, nil, nil, "texture path is empty"
    end

    local ok, image = pcall(love.graphics.newImage, cfg.texture)
    if not ok then
        return nil, nil, nil, tostring(image)
    end
    if not image then
        return nil, nil, nil, "texture could not be loaded"
    end
    local width, height = image:getDimensions()
    return image, math.floor(width + 0.5), math.floor(height + 0.5), nil
end

function Preview:syncTexture(cfg)
    local key = cfg.builtin and "default" or ("file:" .. cfg.texture)

    if self.imageKey == key and self.info.ok then
        return true, self.info
    end
    if self.failedKey == key and not self.info.ok then
        return false, self.info
    end

    local image, width, height, err = self:resolveTexture(cfg)
    if err then
        self.info = { ok = false, error = err }
        self.failedKey = key
        return false, self.info
    end

    if self.ownsImage and self.image and self.image ~= image and self.image.release then
        self.image:release()
    end
    self.image = image
    self.ownsImage = not cfg.builtin
    self.imageKey = key
    self.failedKey = nil
    self.info = { ok = true, width = width, height = height }
    return true, self.info
end

--- Load an explicit texture file and cache its dimensions immediately.
function Preview:loadTexture(path)
    local image, width, height, err = self:resolveTexture({ builtin = false, texture = path })
    local key = "file:" .. tostring(path)
    if err then
        self.info = { ok = false, error = err }
        self.failedKey = key
        self.imageKey = nil
        return nil, err
    end
    if self.ownsImage and self.image and self.image ~= image and self.image.release then
        self.image:release()
    end
    self.image = image
    self.ownsImage = true
    self.imageKey = key
    self.failedKey = nil
    self.info = { ok = true, width = width, height = height }
    return width, height
end

local function makeRebuildKey(cfg, imageKey)
    local source = cfg.source
    local offset = cfg.offset
    return table.concat({
        imageKey,
        tostring(source.x), tostring(source.y), tostring(source.w), tostring(source.h),
        tostring(offset.x), tostring(offset.y),
        tostring(math.floor(cfg.max + 0.5)),
    }, "|")
end

function Preview:rebuild(cfg)
    local source = cfg.source
    local quad = love.graphics.newQuad(source.x, source.y, source.w, source.h, self.info.width, self.info.height)
    local system = love.graphics.newParticleSystem(self.image, math.floor(cfg.max + 0.5))
    system:setQuads(quad)
    system:setOffset(cfg.offset.x, cfg.offset.y)
    Config.applyToSystem(system, cfg)

    self.system = system
    self.rebuildKey = makeRebuildKey(cfg, self.imageKey)
    self.centerX, self.centerY = nil, nil
    self:restart(cfg)
end

function Preview:pushPosition(x, y)
    if not self.system then
        return
    end
    if self.centerX ~= x or self.centerY ~= y then
        self.centerX, self.centerY = x, y
        self.system:setPosition(x, y)
    end
end

--- Apply the config to the preview. Returns valid, error.
function Preview:apply(cfg)
    local appliedKey = Config.signature(cfg)
    if self.appliedKey == appliedKey and self.system then
        return self.info.ok, self.error
    end

    local okTexture, info = self:syncTexture(cfg)
    if not okTexture then
        self.error = info.error
        self.appliedKey = appliedKey
        return false, self.error
    end

    local ok, err = Config.validate(cfg, info)
    if not ok then
        self.error = err
        self.appliedKey = appliedKey
        return false, err
    end

    self.appliedKey = appliedKey
    if not self.system then
        self:rebuild(cfg)
        self.error = nil
        return true, nil
    end

    local rebuildKey = makeRebuildKey(cfg, self.imageKey)
    if rebuildKey ~= self.rebuildKey then
        self:rebuild(cfg)
        self.error = nil
        return true, nil
    end

    self.system:setOffset(cfg.offset.x, cfg.offset.y)
    Config.applyToSystem(self.system, cfg)
    self.error = nil
    return true, nil
end

function Preview:restart(cfg)
    if not self.system then
        return
    end
    self.system:reset()
    self.system:start()
    if cfg.emit > 0 then
        self.system:emit(math.floor(cfg.emit + 0.5))
    end
    self.paused = false
    self.error = nil
end

function Preview:emit(count)
    if self.system and count > 0 then
        self.system:emit(count)
    end
end

function Preview:update(dt)
    if not self.system or self.paused then
        return
    end
    self.system:update(dt * self.timeScale)
end

function Preview:particleCount()
    if not self.system then
        return 0
    end
    return self.system:getCount()
end

local function drawChecker(gx, gy, gw, gh)
    local cell = 16
    local dark = { 0.075, 0.086, 0.106, 1 }
    local light = { 0.105, 0.120, 0.148, 1 }
    love.graphics.setColor(dark)
    love.graphics.rectangle("fill", gx, gy, gw, gh)
    love.graphics.setColor(light)
    for y = 0, math.ceil(gh / cell) - 1 do
        for x = 0, math.ceil(gw / cell) - 1 do
            if (x + y) % 2 == 1 then
                local rx = gx + x * cell
                local ry = gy + y * cell
                love.graphics.rectangle("fill", rx, ry, math.min(cell, gx + gw - rx), math.min(cell, gy + gh - ry))
            end
        end
    end
end

local function drawGuides(cx, cy, cfg, gx, gy, gw, gh)
    local area = cfg.areaSpread
    local guide = { 0.42, 0.62, 0.90, 0.65 }
    local faint = { 0.55, 0.60, 0.70, 0.18 }

    love.graphics.setLineWidth(1)

    -- 32px grid aligned to the emitter origin, bounded to the preview area.
    love.graphics.setColor(faint)
    local left = math.floor(gx / 32) * 32
    local right = gx + gw
    local top = math.floor(gy / 32) * 32
    local bottom = gy + gh
    for x = left, right, 32 do
        love.graphics.line(x, gy, x, bottom)
    end
    for y = top, bottom, 32 do
        love.graphics.line(gx, y, right, y)
    end

    -- Emission area outline.
    if area.distribution ~= "none" then
        love.graphics.setColor(guide)
        if area.distribution == "uniform" or area.distribution == "normal" then
            local w, h = area.dx * 2, area.dy * 2
            love.graphics.rectangle("line", cx - area.dx, cy - area.dy, w, h)
        else
            love.graphics.push()
            love.graphics.translate(cx, cy)
            love.graphics.rotate(math.rad(area.angle))
            love.graphics.ellipse("line", 0, 0, area.dx, area.dy, 64)
            love.graphics.pop()
        end
    end

    -- Direction and spread wedge.
    local dir = math.rad(cfg.direction)
    local spread = math.rad(cfg.spread)
    local length = 58
    local tipX = cx + math.cos(dir) * length
    local tipY = cy + math.sin(dir) * length
    love.graphics.setColor(guide)
    love.graphics.line(cx, cy, tipX, tipY)
    local h = 7
    love.graphics.line(tipX, tipY,
        tipX - math.cos(dir - 0.38) * h,
        tipY - math.sin(dir - 0.38) * h)
    love.graphics.line(tipX, tipY,
        tipX - math.cos(dir + 0.38) * h,
        tipY - math.sin(dir + 0.38) * h)

    if spread > 0 then
        local a1 = dir - spread / 2
        local a2 = dir + spread / 2
        love.graphics.setColor(0.42, 0.62, 0.90, 0.35)
        love.graphics.line(cx, cy, cx + math.cos(a1) * length, cy + math.sin(a1) * length)
        love.graphics.line(cx, cy, cx + math.cos(a2) * length, cy + math.sin(a2) * length)
    end

    -- Origin crosshair.
    love.graphics.setColor(0.95, 0.96, 1.0, 0.55)
    love.graphics.line(cx - 8, cy, cx + 8, cy)
    love.graphics.line(cx, cy - 8, cx, cy + 8)
    love.graphics.circle("fill", cx, cy, 2)
end

function Preview:draw(x, y, w, h, cfg)
    local cx = x + w * 0.5
    local cy = y + h * 0.5
    self:pushPosition(cx, cy)

    love.graphics.push("all")
    if self.background == "checker" then
        drawChecker(x, y, w, h)
    else
        love.graphics.setColor(0.060, 0.068, 0.086, 1)
        love.graphics.rectangle("fill", x, y, w, h)
    end

    drawGuides(cx, cy, cfg, x, y, w, h)

    if self.system then
        love.graphics.setColor(1, 1, 1, 1)
        love.graphics.draw(self.system)
    end
    love.graphics.pop()
end

Preview.getDefaultImage = getDefaultImage

return Preview
