-- Native love3d core renderer prototype: a spinning textured cube with a custom
-- world-space lighting shader whose fragment stage pixelates the output.
-- Run: ./build/love demos/love3d
-- Web: ./build/love --web demos/love3d

local Vec3 = love3d.math.Vec3
local Mat4 = love3d.math.Mat4

local lightingShader = [[
#ifdef VERTEX
layout(location = 3) in vec3 VertexNormal;
uniform mat4 uModel;

varying vec3 vWorldNormal;

vec4 position(mat4 clipSpaceFromLocal, vec4 localPosition)
{
    vWorldNormal = mat3(uModel) * VertexNormal;
    return clipSpaceFromLocal * localPosition;
}
#endif

#ifdef PIXEL
uniform vec3 uLightDirection;
uniform float uAmbient;
uniform float uPixelSize;

varying vec3 vWorldNormal;

vec4 effect(vec4 color, Image tex, vec2 texcoord, vec2 pixcoord)
{
    // Snap to a block center and extrapolate the fragment-local UV and normal
    // to that center so every fragment in a block produces the same sample and
    // lighting result. Derivatives are constant within a triangle.
    vec2 block = floor(pixcoord / uPixelSize);
    vec2 center = (block + 0.5) * uPixelSize;
    vec2 offset = center - pixcoord;

    vec2 uv = texcoord + dFdx(texcoord) * offset.x + dFdy(texcoord) * offset.y;
    vec3 normal = normalize(vWorldNormal + dFdx(vWorldNormal) * offset.x + dFdy(vWorldNormal) * offset.y);

    vec4 base = Texel(tex, uv) * color;
    float ndl = max(dot(normal, normalize(uLightDirection)), 0.0);
    float shade = uAmbient + (1.0 - uAmbient) * ndl;
    return vec4(base.rgb * shade, base.a);
}
#endif
]]

local canvas
local mesh
local camera
local texture
local shader
local canvasW, canvasH = 0, 0
local time = 0
local PIXEL_SIZE = 6.0

local function createTexture()
    local data = love.image.newImageData(8, 8)
    for y = 0, 7 do
        for x = 0, 7 do
            local checker = ((x < 4) ~= (y < 4)) and 1 or 0
            local r = 0.86 - checker * 0.28
            local g = 0.30 + checker * 0.40
            local b = 0.42 + checker * 0.34
            data:setPixel(x, y, r, g, b, 1)
        end
    end
    local result = love.graphics.newImage(data)
    result:setFilter("nearest", "nearest")
    return result
end

local function ensureTarget()
    local w, h = love.graphics.getPixelWidth(), love.graphics.getPixelHeight()
    if canvas and canvasW == w and canvasH == h then
        return
    end
    canvasW, canvasH = w, h
    canvas = love.graphics.newCanvas(w, h, { format = "rgba8", readable = true })
    camera = love3d.camera.newPerspective({
        position = Vec3(0, 0.8, 3.2),
        target = Vec3(0, 0, 0),
        fov = math.pi / 3,
        aspect = w / h,
        near = 0.1,
        far = 100,
    })
    if shader then
        shader:send("uPixelSize", PIXEL_SIZE * love.graphics.getDPIScale())
    end
end

function love.load()
    love.graphics.setBackgroundColor(0.055, 0.065, 0.085)
    mesh = love3d.mesh.newBox(1.2, 1.2, 1.2)
    texture = createTexture()
    shader = love.graphics.newShader(lightingShader)
    shader:send("uLightDirection", { 0.4, 0.85, 0.6 })
    shader:send("uAmbient", 0.28)
    shader:send("uPixelSize", PIXEL_SIZE * love.graphics.getDPIScale())
end

function love.update(dt)
    time = time + dt
    if love.keyboard.isDown("escape") then
        love.event.quit()
    end
end

function love.resize()
    ensureTarget()
end

function love.draw()
    ensureTarget()

    love.graphics.push("all")
    love.graphics.setCanvas({ canvas, depth = true })
    love.graphics.clear(0.055, 0.065, 0.085, 1)

    local transform = Mat4.rotationY(time * 0.8) * Mat4.rotationX(0.35)
    shader:send("uModel", transform:toTransform())
    love3d.render.draw(mesh, camera, {
        shader = shader,
        texture = texture,
        transform = transform,
    })

    love.graphics.setCanvas()
    love.graphics.pop()

    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.setShader()
    canvas:setFilter("nearest", "nearest")
    love.graphics.draw(canvas, 0, 0, 0, love.graphics.getWidth() / canvas:getWidth(),
        love.graphics.getHeight() / canvas:getHeight())
end
