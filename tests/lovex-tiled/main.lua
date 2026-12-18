local function expectError(path, needle)
    local ok, err = pcall(lovex.tiled.load, path)
    assert(not ok, path .. " should have been refused")
    assert(tostring(err):find(needle, 1, true), ("%s: wrong message: %s"):format(path, tostring(err)))
end

function love.load()
    assert(type(lovex) == "table" and type(lovex.tiled) == "table")

    local map = lovex.tiled.load("maps/map.tmj")
    assert(map.width == 2 and map.height == 1 and map.tilewidth == 16)
    assert(map.properties.difficulty == 2, "typed integer property")
    assert(#map.layers == 2 and #map.tilesets == 1)
    assert(map:getLayer("missing") == nil)

    local layer = assert(map:getLayer("floor"))
    assert(layer.type == "tilelayer" and layer.visible == true and layer.opacity == 0.5)
    assert(layer.offsetx == 3 and layer.offsety == 4 and #layer.data == 2)

    local objects = assert(map:getLayer("objects"))
    local spawn = objects.objects[1]
    assert(spawn.class == "enemy" and spawn.point == true)
    assert(spawn.properties.enabled == false, "typed boolean property")
    assert(spawn.x == 5 and spawn.y == 9, "layer offset applied to objects")
    assert(objects.objects[2].width == 16 and objects.objects[2].point == false)

    local tileset = map.tilesets[1]
    assert(tileset.name == "tiles" and tileset.firstgid == 1 and tileset.tilecount == 2)
    assert(tileset.image ~= nil)

    expectError("maps/unsupported.tmj", "orthogonal")
    expectError("maps/diagonal.tmj", "Diagonal")
    expectError("maps/external.tmj", "embedded tilesets")

    -- draw(): the floor covers the first tile, flipped tile next to it
    local canvas = love.graphics.newCanvas(64, 64)
    local function lit(draw)
        love.graphics.setCanvas(canvas)
        love.graphics.clear(0, 0, 0, 0)
        love.graphics.setColor(1, 1, 1, 1)
        draw()
        love.graphics.setCanvas()
        local image = love.graphics.readbackTexture(canvas)
        local count = 0
        for y = 0, 63 do for x = 0, 63 do
            local _, _, _, a = image:getPixel(x, y)
            if a > 0 then count = count + 1 end
        end end
        return count
    end

    local before = {love.graphics.getColor()}
    assert(lit(function() layer:draw() end) > 0, "draw() drew nothing")
    assert(lit(function() layer:draw(10, 20) end) > 0, "draw(x, y) drew nothing")
    assert(lit(function() layer:draw(10, 20, 2) end) > 0, "draw(x, y, scale) drew nothing")
    assert(lit(function() layer:draw(love.math.newTransform(10, 20)) end) > 0, "draw(transform) drew nothing")
    local after = {love.graphics.getColor()}
    for i = 1, 4 do assert(before[i] == after[i], "draw changed the graphics colour") end

    local shapes = lovex.tiled.load("maps/shapes.tmj")
    local names = {}
    for _, l in ipairs(shapes.layers) do names[#names + 1] = l.name end
    assert(table.concat(names, ",") == "floor,hidden,things", "groups are flattened in order")
    assert(shapes:getLayer("floor").offsetx == 105 and shapes:getLayer("floor").opacity == 0.4)
    assert(shapes:getLayer("hidden").visible == false)
    assert(lit(function() shapes:getLayer("hidden"):draw(-110, -210) end) == 0, "hidden group child drew")

    -- Clearing the cache releases the shared textures but existing maps keep working.
    lovex.tiled.clearTextureCache()
    assert(lit(function() layer:draw() end) > 0, "draw() failed after clearTextureCache")
    local reloaded = lovex.tiled.load("maps/map.tmj")
    assert(reloaded.tilesets[1].image ~= nil)

    local things = shapes:getLayer("things")
    local byName = {}
    for _, o in ipairs(things.objects) do byName[o.name] = o end
    assert(byName.area.ellipse == true and #byName.poly.polygon == 3 and #byName.path.polyline == 2)
    assert(byName.tile.gid == 2 and byName.label.text.text == "hello" and byName.label.text.pixelsize == 12)

    print("LOVEX_TILED_TEST_OK")
    love.event.quit()
end
