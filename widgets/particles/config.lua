local M = {}

local function deepCopy(value)
    if type(value) ~= "table" then
        return value
    end
    local copy = {}
    for k, v in pairs(value) do
        copy[k] = deepCopy(v)
    end
    return copy
end

local DEFAULTS = {
    builtin = true,
    texture = "",
    source = { x = 0, y = 0, w = 16, h = 16 },
    offset = { x = 8, y = 8 },
    max = 100,
    insertMode = "top",
    lifetime = { 0.5, 1.0 },
    emitterLifetime = -1,
    emissionRate = 20,
    emit = 0,
    autoDelete = false,
    speed = { 40, 100 },
    direction = 0,
    spread = 45,
    linearAcceleration = { 0, 0, 0, 0 },
    radialAcceleration = { 0, 0 },
    tangentialAcceleration = { 0, 0 },
    linearDamping = { 0, 0 },
    rotation = { 0, 0 },
    spin = { 0, 0 },
    relativeRotation = false,
    sizes = { 1 },
    tint = { { 1, 1, 1, 1 } },
    areaSpread = {
        distribution = "none",
        dx = 0,
        dy = 0,
        angle = 0,
        directionRelativeToCenter = false,
    },
}

local DISTRIBUTIONS = {
    { "none", "none" },
    { "uniform", "uniform" },
    { "normal", "normal" },
    { "ellipse", "ellipse" },
    { "borderellipse", "borderellipse" },
}

local INSERT_MODES = {
    { "top", "top" },
    { "bottom", "bottom" },
    { "random", "random" },
}

function M.default()
    local cfg = deepCopy(DEFAULTS)
    cfg.areaSpread = { distribution = "none", dx = 0, dy = 0, angle = 0, directionRelativeToCenter = false }
    return cfg
end

function M.clone(value)
    return deepCopy(value)
end

local function signatureValue(value)
    local kind = type(value)
    if kind == "number" then
        if math.abs(value) < 1e-12 then value = 0 end
        return string.format("%.12g", value)
    elseif kind == "string" then
        return string.format("%q", value)
    elseif kind == "boolean" then
        return value and "true" or "false"
    elseif kind == "table" then
        local keys = {}
        for key in pairs(value) do keys[#keys + 1] = key end
        table.sort(keys, function(a, b) return tostring(a) < tostring(b) end)
        local parts = {}
        for i, key in ipairs(keys) do
            parts[i] = tostring(key) .. "=" .. signatureValue(value[key])
        end
        return "{" .. table.concat(parts, ",") .. "}"
    end
    return tostring(value)
end

--- Cheap deterministic fingerprint for change detection.
function M.signature(cfg)
    return signatureValue(cfg)
end

function M.distributions()
    return DISTRIBUTIONS
end

function M.insertModes()
    return INSERT_MODES
end

local function isFinite(value)
    return type(value) == "number" and value == value and value ~= math.huge and value ~= -math.huge
end

local function isInt(value)
    return isFinite(value) and value == math.floor(value)
end

local function checkPair(name, pair, minValue, maxValue)
    if type(pair) ~= "table" or #pair ~= 2 then
        return false, name .. " must be a two-value range"
    end
    for i = 1, 2 do
        if not isFinite(pair[i]) then
            return false, name .. " values must be finite numbers"
        end
        if pair[i] < minValue or pair[i] > maxValue then
            return false, string.format("%s values must be between %g and %g", name, minValue, maxValue)
        end
    end
    if pair[1] > pair[2] then
        return false, name .. " minimum must not exceed its maximum"
    end
    return true
end

local function checkQuad(name, quad, minValue, maxValue)
    if type(quad) ~= "table" or #quad ~= 4 then
        return false, name .. " must be a four-value range"
    end
    for i = 1, 4 do
        if not isFinite(quad[i]) then
            return false, name .. " values must be finite numbers"
        end
        if quad[i] < minValue or quad[i] > maxValue then
            return false, string.format("%s values must be between %g and %g", name, minValue, maxValue)
        end
    end
    return true
end

local function checkColor(name, color)
    if type(color) ~= "table" then
        return false, name .. " must be a color table"
    end
    for i = 1, 4 do
        if not isFinite(color[i]) then
            return false, name .. " components must be finite numbers"
        end
        if color[i] < 0 or color[i] > 1 then
            return false, name .. " components must be between 0 and 1"
        end
    end
    return true
end

function M.validate(cfg, texture)
    if type(cfg) ~= "table" then
        return false, "config must be a table"
    end

    if cfg.builtin then
        if type(cfg.texture) ~= "string" then
            return false, "texture must be a string"
        end
    else
        if type(cfg.texture) ~= "string" or cfg.texture:match("^%s*$") then
            return false, "texture path is empty"
        end
    end

    if texture then
        if texture.ok == false then
            return false, texture.error or "texture could not be loaded"
        end
        if not isFinite(texture.width) or not isFinite(texture.height) then
            return false, "texture dimensions are unavailable"
        end
    end
    local texW = texture and texture.width or 16
    local texH = texture and texture.height or 16

    local source = cfg.source
    if type(source) ~= "table" then
        return false, "source must be a table"
    end
    for _, key in ipairs({ "x", "y", "w", "h" }) do
        if not isInt(source[key]) then
            return false, "source " .. key .. " must be an integer"
        end
    end
    if source.x < 0 or source.y < 0 or source.w <= 0 or source.h <= 0 then
        return false, "source rectangle must be positive and inside the texture"
    end
    if source.x + source.w > texW or source.y + source.h > texH then
        return false, "source rectangle must lie inside the texture"
    end

    if type(cfg.offset) ~= "table" or not isFinite(cfg.offset.x) or not isFinite(cfg.offset.y) then
        return false, "offset values must be finite numbers"
    end

    if not isInt(cfg.max) or cfg.max < 1 or cfg.max > 10000 then
        return false, "max must be an integer from 1 to 10000"
    end
    if cfg.insertMode ~= "top" and cfg.insertMode ~= "bottom" and cfg.insertMode ~= "random" then
        return false, "insertMode must be 'top', 'bottom' or 'random'"
    end

    local ok, err = checkPair("lifetime", cfg.lifetime, 0, 60)
    if not ok then return false, err end
    if not isFinite(cfg.emitterLifetime) or (cfg.emitterLifetime ~= -1 and (cfg.emitterLifetime < 0 or cfg.emitterLifetime > 120)) then
        return false, "emitterLifetime must be -1 or from 0 to 120"
    end
    if not isFinite(cfg.emissionRate) or cfg.emissionRate < 0 or cfg.emissionRate > 1000 then
        return false, "emissionRate must be between 0 and 1000"
    end
    if not isInt(cfg.emit) or cfg.emit < 0 or cfg.emit > 1000 then
        return false, "emit must be an integer from 0 to 1000"
    end
    if type(cfg.autoDelete) ~= "boolean" then
        return false, "autoDelete must be a boolean"
    end

    ok, err = checkPair("speed", cfg.speed, 0, 3000)
    if not ok then return false, err end
    if not isFinite(cfg.direction) then
        return false, "direction must be finite"
    end
    if not isFinite(cfg.spread) or cfg.spread < 0 or cfg.spread > 360 then
        return false, "spread must be between 0 and 360"
    end

    ok, err = checkQuad("linearAcceleration", cfg.linearAcceleration, -5000, 5000)
    if not ok then return false, err end
    ok, err = checkPair("radialAcceleration", cfg.radialAcceleration, -5000, 5000)
    if not ok then return false, err end
    ok, err = checkPair("tangentialAcceleration", cfg.tangentialAcceleration, -5000, 5000)
    if not ok then return false, err end
    ok, err = checkPair("linearDamping", cfg.linearDamping, 0, 20)
    if not ok then return false, err end
    ok, err = checkPair("rotation", cfg.rotation, -3600, 3600)
    if not ok then return false, err end
    ok, err = checkPair("spin", cfg.spin, -3600, 3600)
    if not ok then return false, err end
    if type(cfg.relativeRotation) ~= "boolean" then
        return false, "relativeRotation must be a boolean"
    end

    if type(cfg.sizes) ~= "table" or #cfg.sizes < 1 or #cfg.sizes > 8 then
        return false, "sizes must contain 1 to 8 values"
    end
    for i, size in ipairs(cfg.sizes) do
        if not isFinite(size) or size < 0 or size > 20 then
            return false, "size " .. i .. " must be between 0 and 20"
        end
    end

    if type(cfg.tint) ~= "table" or #cfg.tint < 1 or #cfg.tint > 8 then
        return false, "tint must contain 1 to 8 colors"
    end
    for i, color in ipairs(cfg.tint) do
        ok, err = checkColor("tint color " .. i, color)
        if not ok then return false, err end
    end

    local area = cfg.areaSpread
    if type(area) ~= "table" then
        return false, "areaSpread must be a table"
    end
    local validDistribution = false
    for _, entry in ipairs(DISTRIBUTIONS) do
        if area.distribution == entry[1] then
            validDistribution = true
            break
        end
    end
    if not validDistribution then
        return false, "areaSpread distribution is invalid"
    end
    for _, key in ipairs({ "dx", "dy" }) do
        if not isFinite(area[key]) or area[key] < 0 or area[key] > 1000 then
            return false, "areaSpread " .. key .. " must be between 0 and 1000"
        end
    end
    if not isFinite(area.angle) then
        return false, "areaSpread angle must be finite"
    end
    if type(area.directionRelativeToCenter) ~= "boolean" then
        return false, "areaSpread directionRelativeToCenter must be a boolean"
    end

    return true
end

local function flatColors(tint)
    local args = {}
    for _, color in ipairs(tint) do
        args[#args + 1] = color[1]
        args[#args + 1] = color[2]
        args[#args + 1] = color[3]
        args[#args + 1] = color[4] or 1
    end
    return args
end

function M.applyToSystem(system, cfg)
    system:setParticleLifetime(cfg.lifetime[1], cfg.lifetime[2])
    system:setEmitterLifetime(cfg.emitterLifetime)
    system:setEmissionRate(cfg.emissionRate)
    system:setSpeed(cfg.speed[1], cfg.speed[2])
    system:setDirection(math.rad(cfg.direction))
    system:setSpread(math.rad(cfg.spread))
    system:setSizes(table.unpack(cfg.sizes))
    system:setColors(table.unpack(flatColors(cfg.tint)))
    system:setRotation(math.rad(cfg.rotation[1]), math.rad(cfg.rotation[2]))
    system:setSpin(math.rad(cfg.spin[1]), math.rad(cfg.spin[2]))
    system:setRelativeRotation(cfg.relativeRotation)
    system:setLinearAcceleration(cfg.linearAcceleration[1], cfg.linearAcceleration[2], cfg.linearAcceleration[3], cfg.linearAcceleration[4])
    system:setRadialAcceleration(cfg.radialAcceleration[1], cfg.radialAcceleration[2])
    system:setTangentialAcceleration(cfg.tangentialAcceleration[1], cfg.tangentialAcceleration[2])
    system:setLinearDamping(cfg.linearDamping[1], cfg.linearDamping[2])
    local area = cfg.areaSpread
    if area.dx == 0 and area.dy == 0 and area.distribution == "none" then
        system:setEmissionArea("none", 0, 0, math.rad(area.angle), area.directionRelativeToCenter)
    else
        system:setEmissionArea(area.distribution, area.dx, area.dy, math.rad(area.angle), area.directionRelativeToCenter)
    end
    system:setInsertMode(cfg.insertMode)
end

local function numbersEqual(a, b)
    if #a ~= #b then
        return false
    end
    for i = 1, #a do
        if math.abs(a[i] - b[i]) > 1e-9 then
            return false
        end
    end
    return true
end

local function pairEqual(a, b)
    return math.abs(a[1] - b[1]) <= 1e-9 and math.abs(a[2] - b[2]) <= 1e-9
end

local function quadEqual(a, b)
    for i = 1, 4 do
        if math.abs(a[i] - b[i]) > 1e-9 then
            return false
        end
    end
    return true
end

local function tintEqual(a, b)
    if #a ~= #b then
        return false
    end
    for i = 1, #a do
        if not numbersEqual(a[i], b[i]) then
            return false
        end
    end
    return true
end

local function areaEqual(a, b)
    return a.distribution == b.distribution and
        math.abs(a.dx - b.dx) <= 1e-9 and
        math.abs(a.dy - b.dy) <= 1e-9 and
        math.abs(a.angle - b.angle) <= 1e-9 and
        a.directionRelativeToCenter == b.directionRelativeToCenter
end

local function number(value)
    if math.abs(value) < 0.0000005 then
        return "0"
    end
    local text = string.format("%.6f", value)
    text = text:gsub("0+$", "")
    text = text:gsub("%.$", "")
    if text == "-0" then
        return "0"
    end
    return text
end

local function quote(value)
    return string.format("%q", value)
end

local function inlineArray(values)
    local parts = {}
    for i, value in ipairs(values) do
        parts[i] = number(value)
    end
    return "{ " .. table.concat(parts, ", ") .. " }"
end

local function inlineColors(colors)
    local parts = {}
    for i, color in ipairs(colors) do
        parts[i] = inlineArray({ color[1], color[2], color[3], color[4] or 1 })
    end
    return "{ " .. table.concat(parts, ", ") .. " }"
end

local function indentBlock(entries, indent)
    local out = {}
    for i, entry in ipairs(entries) do
        out[i] = indent .. entry
    end
    return table.concat(out, "\n")
end

function M.serialize(cfg, includeDefaults)
    local lines = {}
    local function add(key, value)
        lines[#lines + 1] = "    " .. key .. " = " .. value .. ","
    end
    local function addIfChanged(key, value, equal)
        if includeDefaults or not equal then
            add(key, value)
        end
    end

    local spriteLines = {}
    if cfg.builtin then
        spriteLines[#spriteLines + 1] = "    default = true,"
        if includeDefaults or not numbersEqual({ cfg.source.x, cfg.source.y, cfg.source.w, cfg.source.h }, { 0, 0, 16, 16 }) then
            spriteLines[#spriteLines + 1] = string.format("    source = { x = %d, y = %d, w = %d, h = %d },", cfg.source.x, cfg.source.y, cfg.source.w, cfg.source.h)
        end
        if includeDefaults or math.abs(cfg.offset.x - 8) > 1e-9 or math.abs(cfg.offset.y - 8) > 1e-9 then
            spriteLines[#spriteLines + 1] = string.format("    offset = { x = %s, y = %s },", number(cfg.offset.x), number(cfg.offset.y))
        end
    else
        spriteLines[#spriteLines + 1] = "    texture = " .. quote(cfg.texture) .. ","
        spriteLines[#spriteLines + 1] = string.format("    source = { x = %d, y = %d, w = %d, h = %d },", cfg.source.x, cfg.source.y, cfg.source.w, cfg.source.h)
        spriteLines[#spriteLines + 1] = string.format("    offset = { x = %s, y = %s },", number(cfg.offset.x), number(cfg.offset.y))
    end
    lines[#lines + 1] = "    sprite = {\n" .. indentBlock(spriteLines, "    ") .. "\n    },"

    addIfChanged("max", tostring(math.floor(cfg.max + 0.5)), cfg.max == DEFAULTS.max)
    addIfChanged("insertMode", quote(cfg.insertMode), cfg.insertMode == DEFAULTS.insertMode)
    addIfChanged("lifetime", inlineArray(cfg.lifetime), pairEqual(cfg.lifetime, DEFAULTS.lifetime))
    addIfChanged("emitterLifetime", number(cfg.emitterLifetime), math.abs(cfg.emitterLifetime - DEFAULTS.emitterLifetime) <= 1e-9)
    addIfChanged("emissionRate", number(cfg.emissionRate), math.abs(cfg.emissionRate - DEFAULTS.emissionRate) <= 1e-9)
    addIfChanged("emit", tostring(math.floor(cfg.emit + 0.5)), cfg.emit == DEFAULTS.emit)
    addIfChanged("autoDelete", tostring(cfg.autoDelete), cfg.autoDelete == DEFAULTS.autoDelete)
    addIfChanged("speed", inlineArray(cfg.speed), pairEqual(cfg.speed, DEFAULTS.speed))
    addIfChanged("direction", number(math.rad(cfg.direction)), math.abs(cfg.direction - DEFAULTS.direction) <= 1e-9)
    addIfChanged("spread", number(math.rad(cfg.spread)), math.abs(cfg.spread - DEFAULTS.spread) <= 1e-9)
    addIfChanged("linearAcceleration", inlineArray(cfg.linearAcceleration), quadEqual(cfg.linearAcceleration, DEFAULTS.linearAcceleration))
    addIfChanged("radialAcceleration", inlineArray(cfg.radialAcceleration), pairEqual(cfg.radialAcceleration, DEFAULTS.radialAcceleration))
    addIfChanged("tangentialAcceleration", inlineArray(cfg.tangentialAcceleration), pairEqual(cfg.tangentialAcceleration, DEFAULTS.tangentialAcceleration))
    addIfChanged("linearDamping", inlineArray(cfg.linearDamping), pairEqual(cfg.linearDamping, DEFAULTS.linearDamping))
    addIfChanged("rotation", inlineArray({ math.rad(cfg.rotation[1]), math.rad(cfg.rotation[2]) }), pairEqual(cfg.rotation, DEFAULTS.rotation))
    addIfChanged("spin", inlineArray({ math.rad(cfg.spin[1]), math.rad(cfg.spin[2]) }), pairEqual(cfg.spin, DEFAULTS.spin))
    addIfChanged("relativeRotation", tostring(cfg.relativeRotation), cfg.relativeRotation == DEFAULTS.relativeRotation)
    addIfChanged("sizes", inlineArray(cfg.sizes), numbersEqual(cfg.sizes, DEFAULTS.sizes))
    addIfChanged("tint", inlineColors(cfg.tint), tintEqual(cfg.tint, DEFAULTS.tint))

    if includeDefaults or not areaEqual(cfg.areaSpread, DEFAULTS.areaSpread) then
        local area = cfg.areaSpread
        local areaLines = {
            "        distribution = " .. quote(area.distribution) .. ",",
            "        dx = " .. number(area.dx) .. ",",
            "        dy = " .. number(area.dy) .. ",",
            "        angle = " .. number(math.rad(area.angle)) .. ",",
            "        directionRelativeToCenter = " .. tostring(area.directionRelativeToCenter) .. ",",
        }
        lines[#lines + 1] = "    areaSpread = {\n" .. table.concat(areaLines, "\n") .. "\n    },"
    end

    return "{\n" .. table.concat(lines, "\n") .. "\n}"
end

return M
