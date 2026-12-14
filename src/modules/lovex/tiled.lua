R"luastring"--(
-- Tiled Lua exports. Maps and objects remain ordinary data; drawing is optional.
local tiled = {}
local mapMethods = {}
local tileLayerMethods = {}

local function directory(path)
    return path:match("^(.*)/[^/]*$") or ""
end

local function join(base, path)
    local parts = {}
    for part in (base .. "/" .. path):gmatch("[^/]+") do
        if part == ".." then
            if #parts == 0 then error("Tiled image path escapes the game directory: " .. path, 3) end
            parts[#parts] = nil
        elseif part ~= "." then
            parts[#parts + 1] = part
        end
    end
    return table.concat(parts, "/")
end

local function copyProperties(properties)
    local result = {}
    for name, value in pairs(properties or {}) do result[name] = value end
    return result
end

local function loadTileset(raw, dir)
    assert(not raw.source, "External Tiled tilesets are not supported: " .. tostring(raw.source))
    assert(raw.image and raw.tilewidth and raw.tileheight, "Tiled tileset must have an image and tile dimensions")
    local image = love.graphics.newImage(join(dir, raw.image))
    local imageWidth, imageHeight = image:getDimensions()
    local margin, spacing = raw.margin or 0, raw.spacing or 0
    local columns = math.floor((imageWidth - 2 * margin + spacing) / (raw.tilewidth + spacing))
    local rows = math.floor((imageHeight - 2 * margin + spacing) / (raw.tileheight + spacing))
    assert(columns > 0 and rows > 0, "Tiled tileset image is smaller than a tile: " .. raw.image)
    local tileset = {
        firstgid = assert(raw.firstgid, "Tiled tileset is missing firstgid"),
        name = raw.name or "", image = image,
        tilewidth = raw.tilewidth, tileheight = raw.tileheight,
        tilecount = columns * rows, properties = copyProperties(raw.properties),
        tileoffset = raw.tileoffset or {x = 0, y = 0}, quads = {},
    }
    for id = 0, tileset.tilecount - 1 do
        local x = margin + (id % columns) * (raw.tilewidth + spacing)
        local y = margin + math.floor(id / columns) * (raw.tileheight + spacing)
        tileset.quads[id] = love.graphics.newQuad(x, y, raw.tilewidth, raw.tileheight, imageWidth, imageHeight)
    end
    return tileset
end

function mapMethods:getLayer(name)
    return self._layersByName[name]
end

function tileLayerMethods:draw(x, y, scale)
    if not self.visible then return end
    love.graphics.push("all")
    if type(x) == "userdata" then
        love.graphics.applyTransform(x)
    else
        love.graphics.translate(x or 0, y or 0)
        love.graphics.scale(scale or 1)
    end
    local r, g, b, a = love.graphics.getColor()
    love.graphics.setColor(r, g, b, a * self.opacity)
    for _, tile in ipairs(self._tiles) do
        local ts = tile.tileset
        local tx = self.offsetx + tile.col * self._map.tilewidth + (ts.tileoffset.x or 0)
        local ty = self.offsety + (tile.row + 1) * self._map.tileheight - ts.tileheight + (ts.tileoffset.y or 0)
        local sx = tile.flipH and -1 or 1
        local sy = tile.flipV and -1 or 1
        love.graphics.draw(ts.image, ts.quads[tile.localId],
            tile.flipH and tx + ts.tilewidth or tx,
            tile.flipV and ty + ts.tileheight or ty, 0, sx, sy)
    end
    love.graphics.pop()
end

local function getTileset(tilesets, gid)
    for i = #tilesets, 1, -1 do
        local ts = tilesets[i]
        if gid >= ts.firstgid then
            local id = gid - ts.firstgid
            assert(ts.quads[id], "Tiled tile ID is outside its tileset: " .. gid)
            return ts, id
        end
    end
    error("No Tiled tileset for tile ID: " .. gid, 3)
end

function tiled.load(path)
    assert(type(path) == "string", "Tiled map path must be a string")
    local chunk, err = love.filesystem.load(path)
    if not chunk then error("Failed to load Tiled map: " .. path .. ": " .. tostring(err), 2) end
    local raw = chunk()
    assert(type(raw) == "table", "Tiled map must return a table: " .. path)
    assert(raw.orientation == "orthogonal", "Only orthogonal Tiled maps are supported")
    assert(not raw.infinite, "Infinite Tiled maps are not supported")
    local map = setmetatable({
        width = assert(raw.width), height = assert(raw.height),
        tilewidth = assert(raw.tilewidth), tileheight = assert(raw.tileheight),
        properties = copyProperties(raw.properties), tilesets = {}, layers = {}, _layersByName = {},
    }, {__index = mapMethods})
    for _, rawTileset in ipairs(raw.tilesets or {}) do
        map.tilesets[#map.tilesets + 1] = loadTileset(rawTileset, directory(path))
    end
    table.sort(map.tilesets, function(a, b) return a.firstgid < b.firstgid end)
    for _, source in ipairs(raw.layers or {}) do
        local layer = {
            name = source.name or "", type = source.type, class = source.class or "",
            visible = source.visible ~= false, opacity = source.opacity or 1,
            offsetx = source.offsetx or 0, offsety = source.offsety or 0,
            properties = copyProperties(source.properties),
        }
        assert(not map._layersByName[layer.name], "Duplicate Tiled layer name: " .. layer.name)
        assert((source.x or 0) == 0 and (source.y or 0) == 0,
            "Non-zero Tiled layer x/y is not supported; use pixel offsets: " .. layer.name)
        if source.type == "tilelayer" then
            layer.width, layer.height = assert(source.width), assert(source.height)
            layer.data, layer._tiles, layer._map = source.data or {}, {}, map
            assert(#layer.data == layer.width * layer.height, "Tiled tile layer has an invalid data length: " .. layer.name)
            for i, rawgid in ipairs(layer.data) do
                assert(type(rawgid) == "number", "Tiled tile data must contain numeric IDs")
                assert((rawgid & 0x30000000) == 0, "Diagonal and hexagonal Tiled tile flips are not supported")
                local gid = rawgid & 0x0fffffff
                if gid ~= 0 then
                    local ts, id = getTileset(map.tilesets, gid)
                    layer._tiles[#layer._tiles + 1] = {
                        col = (i - 1) % layer.width, row = (i - 1) // layer.width,
                        tileset = ts, localId = id,
                        flipH = (rawgid & 0x80000000) ~= 0, flipV = (rawgid & 0x40000000) ~= 0,
                    }
                end
            end
            setmetatable(layer, {__index = tileLayerMethods})
        elseif source.type == "objectgroup" then
            layer.objects = {}
            for _, object in ipairs(source.objects or {}) do
                assert((object.shape == nil or object.shape == "point" or object.shape == "rectangle")
                    and not object.ellipse and not object.polygon and not object.polyline and not object.text,
                    "Only Tiled point and rectangle objects are supported: " .. tostring(object.name))
                layer.objects[#layer.objects + 1] = {
                    id = object.id, name = object.name or "", class = object.class or object.type or "",
                    x = (object.x or 0) + layer.offsetx, y = (object.y or 0) + layer.offsety,
                    width = object.width or 0, height = object.height or 0,
                    rotation = object.rotation or 0, visible = object.visible ~= false,
                    point = object.point == true or object.shape == "point",
                    properties = copyProperties(object.properties),
                }
            end
        else
            error("Unsupported Tiled layer type: " .. tostring(source.type))
        end
        map.layers[#map.layers + 1] = layer
        map._layersByName[layer.name] = layer
    end
    return map
end

return tiled
--)luastring"--"
