# LOVE + lovex engine guide

This repository is a LÖVE 12 engine fork running Lua 5.5 on desktop and the web. It adds native `lovex` modules for common game development tasks without replacing, hiding, or wrapping the standard `love` API.

Use this document as the practical map for building games on this engine. For complete per-function signatures and field types, read `definitions/love.lua` and the generated reference in `docs/html/index.html` (the separate docs repository).

---

## 1. Quick start

### Minimal game

```lua
-- conf.lua
function love.conf(t)
    t.identity = "my-game"
    t.window.title = "My Game"
    t.window.width = 1280
    t.window.height = 720
    t.window.vsync = 1
    t.modules.physics = false -- optional
end

-- main.lua
local Vec2 = lovex.math.Vec2
local playerPos = Vec2(100, 100)
local speed = 220

function love.update(dt)
    lovex.input.update(dt)
    local move = lovex.input.value("move")
    playerPos:addScaled(move, speed * dt)
end

function love.draw()
    love.graphics.clear(0.08, 0.09, 0.12, 1)
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.circle("fill", playerPos.x, playerPos.y, 12)
end
```

`lovex` is always loaded and is not listed in `love.conf` module switches. There is no `require("lovex")`.

### Build and run

Run from the repository root (`love/`):

```bash
./build.sh desktop                 # build web runtime, then desktop executable -> build/love
./build.sh run [game]              # run a game folder; default is demos/
./build/love my-game               # run a game directory, .lua file, or .love file
./build/love --quit-on-error my-game  # print errors and exit non-zero
./build.sh web my-game [out]       # package a web build
./build/love --web my-game         # package to temp dir and serve locally until Ctrl-C
./build/love --web-build my-game out
./build/love --web my-game/aabb.lua  # standalone Lua packaging
./build.sh smoke [suite|both]      # run smoke tests
```

- Staged binary: `build/love`.
- Desktop build tree: `build-macos/`; web runtime build tree: `build-web-emscripten/`.
- Web dependency source is external: default `../megasource-web`, override with `MEGASOURCE_WEB`.
- Desktop libraries come from Homebrew: SDL3, FreeType, HarfBuzz, `lua@5.5`, OpenAL Soft, libmodplug, libtheora, libvorbis, libogg, zlib.
- Web builds need Emscripten: defaults to `~/dev/ext/emsdk`, override with `EMSDK_ROOT`.

### CLI modes

- `love <game>` runs a directory containing `main.lua`, a standalone `.lua` file, or a `.love` archive.
- `love --web [game]` builds into a temporary directory, starts a loopback server, prints the URL, and serves until interrupted.
- `love --web-build <game> [output]` writes static files: `game.data`, `game.js`, `index.html`, `love.js`, `love.wasm`, `theme/love.css`.
- A web build from a folder includes the folder's files and nested assets recursively.
- A web build from a standalone `.lua` file includes only that file as `main.lua`; it warns on stderr when sibling files/assets exist.
- `love --widget` prints the muted-color developer widget catalog.
- `love --widget list` prints plain widget names.
- `love --widget particles [FOLDER]` runs the particle editor widget; optional folder is its asset browser root. Widgets do not load a game's `conf.lua` or `main.lua`.
- `love --quit-on-error ...` reports script errors to stderr and exits non-zero.
- `love --version`, `love --help`.
- CLI messages honor `NO_COLOR`, `FORCE_COLOR`/`CLICOLOR_FORCE`, and TTY detection.

### Lua 5.5 and web constraints

- Desktop and web both run Lua 5.5. There is no LuaJIT, `jit`, `ffi`, or LuaJIT `bit`.
- Use `table.unpack` (not global `unpack`), `math.atan(y, x)` (not `math.atan2`), `//` integer division, and Lua 5.5 integer rules.
- Web build is single-threaded: no `love.thread`, no FFI, GLSL ES 3 shaders only.
- Web runtime stack is 2 MiB.
- `love.filesystem` is the portable asset API; web builds package game files into `game.data`.

---

## 2. Standard LÖVE 12 API

The full standard API is described by `definitions/love.lua`; this section covers what a game normally needs and the fork-specific differences from LÖVE 11.5.

### Core modules and callbacks

Standard modules available in games include:

| Module | Use |
|---|---|
| `love.graphics` | shapes, images, canvases, fonts, shaders, blend state, scissor, transforms |
| `love.audio` | sounds, music streams, volume, effects |
| `love.filesystem` | read/write game files and save data through `love.filesystem.write/read/getInfo` |
| `love.keyboard`, `love.mouse`, `love.joystick`, `love.touch` | raw devices; use `lovex.input` for named actions and pointer transforms |
| `love.image` | decode images and create `ImageData` |
| `love.math` | `Transform`, random helpers, noise, matrix/vector helpers |
| `love.physics` | Box2D physics (when enabled) |
| `love.sound` / `love.audio` | audio sources and decoding |
| `love.timer` | `getTime`, `step`, `sleep` |
| `love.window` | window/display queries and settings |
| `love.event` | event queue and quit |
| `love.system` | clipboard, OS info, opening URLs |
| `love.joystick`, `love.keyboard`, `love.mouse`, `love.touch` | raw devices |
| `love.data`, `love.font` | low-level data and font utilities |

Standard callbacks used by your game:

```lua
function love.load() end
function love.update(dt) end
function love.draw() end
function love.keypressed(key, scancode, isrepeat) end
function love.mousepressed(x, y, button, istouch, presses) end
function love.mousereleased(x, y, button, istouch, presses) end
function love.mousemoved(x, y, dx, dy, istouch) end
function love.textinput(text) end
function love.resize(w, h) end
function love.focus(f) end
function love.quit() return false end
```

`love.update(dt)` receives seconds since the previous frame. Avoid assuming a fixed `dt`; clamp very large `dt` after pauses or debugger breaks if needed.

### LÖVE 12 changes from 11.5

From the engine's `definitions/love.lua` header:

- **Merged/renamed types**
  - `love.graphics.Canvas` and `love.graphics.Image` are `love.graphics.Texture`.
  - `love.graphics.Text` is `love.graphics.TextBatch`.
  - `love.physics.Fixture` is `love.physics.Shape`; body/shape constructors use the newer signatures.
- **Deprecated but still present:** `love.graphics.stencil`, `getStencilTest`, `setStencilTest`, `newText`, `setNewFont`, `newVideo`, `love.filesystem.newFile`, `love.thread.newThread`, `newChannel`, `getChannel`.
- **Joint API changes:** damping/frequency accessors renamed to damping/stiffness forms; `WheelJoint` spring fields renamed; `MotorJoint` gains max force/torque/correction factor; pulley/revolute changes.
- **New in this build:** graphics buffers and compute shaders (`newBuffer`, `newComputeShader`, `drawFromShader`, `drawIndirect`, `dispatchThreadgroups`, `copyBuffer`, readback functions), texture views and array/cube/volume textures, per-draw blend/stencil state, `love.math.perlinNoise`/`simplexNoise`, sensor access, touch device types, and all `lovex` modules.

### Graphics basics

```lua
local canvas = love.graphics.newCanvas(320, 180)
local image = love.graphics.newImage("assets/player.png")
local font = love.graphics.newFont("assets/fonts/ui.ttf", 24)
local shader = love.graphics.newShader[[
vec4 effect(vec4 color, Image tex, vec2 tc, vec2 sc) {
    return Texel(tex, tc) * color;
}
]]

love.graphics.setCanvas(canvas)
love.graphics.clear(0, 0, 0, 1)
love.graphics.setCanvas()

love.graphics.setBlendMode("alpha", "premultiplied")
love.graphics.setColor(1, 1, 1, 1)
love.graphics.draw(image, x, y, rotation, sx, sy, originX, originY)
```

- Coordinates are y-down; angles are radians.
- Canvas clears default to transparent unless a clear color is passed.
- Premultiplied alpha is the engine's expected composite convention. Draw/compositing helpers preserve and restore state.
- Shader `effect()` returns color; shader color math belongs in the shader, not in `lovex.post` or `lovex.render`.

### Networking, physics, audio

- `love.physics` is optional; disable it in `conf.lua` if unused.
- `love.audio.newSource(path, "static"|"stream")`, `Source:play/pause/stop/setVolume`, and `love.audio.play/pause` are standard.
- `lovex.post` is visual post-processing only; it is unrelated to audio.
- The web build has no threads; assets should be loaded during `love.load` or a loading screen without blocking assumptions about threads.

---

## 3. `lovex` overview

`lovex` modules are native C++ and available on desktop and web. They add support and never take over `love.*` callbacks, the game loop, or assets.

| Module | Purpose |
|---|---|
| `lovex.math` | inline `Vec2`/`Vec3`/`Vec4`, polar vectors, scalar helpers |
| `lovex.aabb` | pure AABB math and swept collision world (grid/BVH) |
| `lovex.input` | named actions, contexts, buffering, interactions, pointer transform |
| `lovex.viewport` | canvas + camera, atomic push/pop stack, limits |
| `lovex.render` | layered `Draw`, `ScreenManager`, transitions, pointer composition |
| `lovex.graphics` | ninepatch, reusable sprite frames, stateless texture-grid clips |
| `lovex.text` | rich styled text wrapping, cached rendering, typewriter animation |
| `lovex.post` | shader-agnostic effect chain over canvases |
| `lovex.gui` | `gui.simple` declarative forms and `gui.imgui` raw contexts |
| `lovex.tiled` | Tiled JSON maps, layers, tilesets, objects, groups |
| `lovex.json` | strict JSON encode/decode and filesystem helpers |
| `lovex.array` | typed native arrays with 1-based indexing |
| `lovex.random` | deterministic xoshiro/ChaCha20 RNGs, choice and shuffle |
| `lovex.util` | table/string helpers, fit/color utilities, `StateMachine` |
| `lovex.tween` | Penner easing functions |
| `lovex.debug` | pretty print, logs, spans, captures, providers/questions, REPL, UI, JSON server |

Not present (do not invent): `lovex.camera`, `lovex.timer`, `lovex.assets`, ECS, CanvasPool, or a required scene graph. `lovex.viewport` and `lovex.render` cover screen/canvas/camera needs.

### Common conventions

- Lua tables with a documented schema reject unknown fields unless explicitly stated.
- Numeric options must be finite unless stated; negative/zero constraints are enforced.
- Array APIs are contiguous and 1-based; holes and extra table keys error.
- World/camera coordinates are y-down with LÖVE transforms.
- `lovex` objects are plain userdata with read-only fields where documented; changing fields errors.
- Use `pcall` around gameplay/network/asset validation errors; web native errors route through the engine exception path so `pcall` works.

---

## 4. `lovex.math`

Inline native vector userdata (no per-value Lua table allocation). `Vec2`, `Vec3`, `Vec4` share the same API shape.

```lua
local Vec2 = lovex.math.Vec2
local p = Vec2(10, 20)
local v = Vec2(3, -4)
p:addScaled(v, 0.5)
local x, y = p:unpack()
local unit = v:normalized()
local angle = v:angle()
local normal = v:perp()
```

### Constructors

- `lovex.math.Vec2(x?, y?)`, `Vec3(x?, y?, z?)`, `Vec4(x?, y?, z?, w?)`; missing components default to 0.
- `lovex.math.polarVec2(angle, radius?) -> Vec2` = `(cos(angle)*radius, sin(angle)*radius)`; radius defaults to 1.
- `Vec2.fromAngle(angle, radius?)` is equivalent to `polarVec2`.

### Fields, operators, and methods

- Writable fields: `x`, `y`; `z` on Vec3; `z`, `w` on Vec4.
- Operators: `+`, `-`, unary `-`, scalar `*`/`/`, component-wise `*`/`/`, `==`, `tostring`.
- Standard methods: `copy()`, `length()`, `lengthSquared()`, `dot(u)`, `distance(u)`, `distanceSquared(u)`, `normalized()`, `lerp(u, t)`, `unpack()`, `type()`.
- In-place methods (return the same vector): `set(...)`, `add(u)`, `sub(u)`, `scale(s)`, `addScaled(u, s)`, `normalize()`.
- Shared extras: `clampLength(max)`, `project(onto)`, `reflect(normal)`, `rotated(radians)` (returns new vector), `rotate(radians)` (mutates).
- Vec2 extras: `Vec2:cross(u) -> number`, `Vec2:angle()`, `Vec2:angleTo(other)`, `Vec2:perp()`.
- Vec3 extras: `Vec3:cross(u) -> Vec3`.
- Methods are also exposed as static calls on the constructor table: `Vec2.addScaled(v, u, s)`, useful for hot loops.

### Scalar helpers and angles

- `clamp(v, min, max)`: if bounds are inverted, returns the midpoint (game-helper behavior).
- `lerp(a, b, t)`, `inverseLerp(a, b, v)` (`nil` if `a == b`), `smoothstep(a, b, v)`, `remap(v, inMin, inMax, outMin, outMax)`.
- `sign(v)` (`-1`, `0`, `1`), `round(v, places?)`, `wrap(v, min, max)`, `pingpong(v, length)`, `approach(current, target, step)`.
- `approximately(a, b, epsilon?)` (default `1e-6`).
- `normalizeAngle(radians)` maps to `[-pi, pi)`; `angleDelta(from, to)` shortest signed delta; `lerpAngle(a, b, t)` shortest arc; `distance(x1, y1, x2, y2)`.

Angles are radians in the native vector API.

---

## 5. `lovex.aabb`

Top-left origin boxes with width/height, pure math, and a swept AABB collision world.

```lua
local AABB = lovex.aabb.AABB
local Vec2 = lovex.math.Vec2
local wall = AABB(32, 0, 16, 16)
local player = AABB(0, 0, 12, 12)
local t, normal, overlapX, overlapY, started = lovex.aabb.sweep(player, wall, Vec2(40, 0))
```

### AABB values

- `AABB(x, y, w, h)` or `AABB(pos: Vec2, size: Vec2)`. Negative width/height is stored as 0.
- Fields: `x`, `y`, `w`, `h`.
- Mutators returning the box: `set(x, y, w, h)`, `setCenter(center)`, `setSize(size)`, `move(delta)`, `includePoint(point)`, `merge(other)`.
- Queries: `getCenter() -> Vec2`, `getSize() -> Vec2`, `copy()`, `type() -> "AABB"`.
- `fromPoints(a, b)`, `fromCenter(center, size)`.

### Pure box functions

- `intersects(a, b, expand?)`: touching edges count; optional finite `expand` grows `a` on every side.
- `containsPoint(box, point)`, `containsBox(box, other)`: edges count as inside.
- `intersection(a, b) -> AABB?`: only positive-area overlaps (touching returns `nil`).
- `union(a, b)`, `closestPoint(box, point)`, `distanceSquared(box, point)`.
- `sweep(moving, stationary, velocity) -> time?, normal?, overlapX?, overlapY?, startedOverlapping?`: earliest closed intersection fraction in `[0, 1]`, or no values if none. At `time`, `overlapX`/`overlapY` are non-negative interval intersection lengths (one is 0 at a face or corner; both positive for an initial overlap). `normal` is present only for a unique face contact; it is `nil` for corner contacts and initial overlaps. `startedOverlapping` is true only when both overlaps were positive at time 0; initial touches return `time = 0` with side/foot normal when one overlap is positive.
- `raycast(box, origin, direction, maxTime?) -> time?, normal?`: default `maxTime` 1; normal points back along the ray when starting inside.
- Layer helpers: `lovex.aabb.layer(...indices) -> integer` ORs `1 << index` for indices `0..31`; `hasLayer(mask, index) -> boolean`.

### Collision world

```lua
local world = lovex.aabb.newWorld({ cellSize = 16 }) -- default mode: grid
local bvh = lovex.aabb.newWorld("bvh")

local wall = world:newBody(AABB(32, 0, 16, 16), { layer = 1, mask = 2 })
local body = world:newBody(AABB(0, 2, 12, 12), { layer = 2, mask = 1 })

local hits = body:query(Vec2(40, 0))     -- all swept contacts, sorted by time
local first = lovex.aabb.mergeEarliest(hits) -- optional convenience summary
local nearby = world:query(AABB(0, 0, 64, 64), 1)
local hitBody, normal, time = world:raycast(Vec2(0, 5), Vec2(1, 0), 200, 1)
```

- `newWorld(settings?)` or `newWorld("grid"|"bvh")`.
- Grid settings are per-world only: `cellSize = 64`, `largeBodyMinCells = 64`, `longPathMinCells = 256` (positive integers). BVH ignores grid tuning.
- `world:newBody(box, { layer?, mask?, enabled? })`: defaults `layer = 1`, `mask` all bits, `enabled = true`.
- **Keep every returned Body referenced from Lua.** Collecting its userdata detaches and removes it from the world.
- Bodies: `isEnabled()`, `setEnabled(bool)`, `getBox()`, `getPosition()`, `getCenter()`, `getSize()`, `setPosition(pos|x,y)`, `setCenter(center|x,y)`, `setBox(box)`, `destroy()`, `isDestroyed()`.
- Fields `body.layer`, `body.mask`, `body.userdata` are exposed. Disabled bodies and disabled queries are skipped.
- `world:query(box, mask?) -> Body[]`: matches enabled bodies with `body.layer & mask ~= 0`.
- `world:raycast(origin, direction, limit?, mask?) -> Body?, Vec2?, number?`.
- `body:query(displacement, mask?) -> SweepHit[]`: non-mutating swept query returning **every** body whose closed boxes intersect during displacement, sorted by `(time, internal creation serial)`. Initial touches and overlaps are reported at time 0. Optional `mask` overrides only the moving body's mask; other bodies' masks do not filter queries.
- Each `SweepHit` has `body`, `time` (displacement fraction 0..1), `normal?` (nil for corner or started-overlap contacts), `position` (moving body top-left at time), `overlapX`, `overlapY`, projected world-space interval endpoints `overlapMinX`/`overlapMaxX` and `overlapMinY`/`overlapMaxY` (equal contact coordinates when that overlap length is 0), and `startedOverlapping`.
- `lovex.aabb.mergeEarliest(hits, timeDelta?) -> MergedSweepHit?`: optional convenience summary of hits with `time <= minTime + timeDelta` (default `1e-9` in displacement-fraction units; `0` means exact earliest). Empty input returns nil. Result fields: `time`, `position` (earliest hit), `commonNormal?` (only when every clustered hit has the same non-nil face normal; nil if any corner/overlap or normals disagree), `overlapX`/`overlapY` (sum of clustered hits' overlap lengths), `startedOverlapping` (any cluster hit), and `hits` (clustered originals). It does not choose physics or move bodies.
- Geometry/query only: `world:move`, slide logic, and `MoveSettings`/`Hit` do not exist. Applications choose movement response from `SweepHit[]`.
- `world:remove(body)`, `world:clear()`, `world:getBodyCount()`.
- `world:debugDraw(transform?, colors?)`: draws broadphase and boxes with rectangles; restores graphics state. Colors keys: `grid`, `enabled`/`box`, `disabled`, `large`, `largeDisabled`.
- Broadphase: grid is strongest for many short local queries/sweeps; BVH is strongest for long diagonal sweeps and rays with many bodies.

---

## 6. `lovex.input`

Named actions with edges, buffering, contexts, axis/vector values, and a pointer transform. Raw `love.keyboard`/`mouse`/`joystick` callbacks remain untouched.

```lua
local input = lovex.input
input.bind("move", "vector2", {
    { keys = { up = "scan:w", down = "scan:s", left = "scan:a", right = "scan:d" } },
    "stick:left",
    "dpad",
}, { deadzone = 0.25 })
input.bind("jump", "button", { "scan:space", "pad:a" }, { buffer = 0.12 })

function love.update(dt)
    input.update(dt)
    local move = input.value("move")
    if input.claim("jump") then
        -- consume buffered press once
    end
end
```

### Updating and queries

Call `input.update(dt)` once per simulation tick before game logic. Actions:

- `input.bind(name, type, bindings[], options?)` adds an action to the implicit default context. Raises on duplicate names, unknown option keys, invalid option values, or malformed bindings.
- `input.held(name)`, `pressed(name)`, `released(name)`, `value(name)` query action state after `input.update`. Unknown actions return `false` (or `nil` for `value`).
- Button value is `0..1`; axis is signed with deadzone; vector2 returns `Vec2` with radial deadzone and diagonal normalization; digital axis contributes `1`.
- `input.claim(name)` consumes the oldest unexpired buffered press and returns `true`; otherwise `false`. It requires a positive `buffer` option. Remaining presses stay queued until consumed or expired.
- `input.buffered(name)` tests whether the action has any press inside its buffer window (`now - buffer <= pressTime <= now`) without consuming it. It returns `false` for unknown actions or actions with `buffer <= 0`; `input.pressed`/`held` are unaffected.
- `input.status(name)` returns `nil` for unknown actions, otherwise a status snapshot with fields listed below. `status.buffered` matches `input.buffered(name)`, and `status.bufferLeft` is the seconds remaining on the oldest valid buffered press (`0` when none).
- A press and release between two updates both produce edges on the next update.
- Window focus loss releases keyboard/mouse/touch controls; gamepad unplug releases that device.
- `input.clear()` resets state; `input.inject(event)` queues synthetic event tables for tests/replays (types: `keydown`, `keyup`, `mousedown`, `mouseup`, `mousemove`, `gamepadpressed`, `gamepadreleased`, `gamepadaxis`, `touchdown`, `touchup`, `touchmove`, `focuslost`).

### Bindings

- `scan:<key>` is physical key; `key:<key>` is logical key. Use `scan:` for WASD so layout doesn't move controls.
- `mouse:left`, `mouse:right`, `mouse:middle`, `mouse:x1`, or numeric buttons.
- `pad:a`, `pad:b`, `pad:x`, `pad:y`, `pad:start`, `pad:leftshoulder`, `pad:dpadleft`, `pad:leftx`, `pad:triggerleft`, etc.
- `stick:left`, `stick:right`, `dpad` are vector bindings.
- Digital directions: `stick:left:up`, `:down`, `:left`, `:right` (and right stick) can feed button actions.
- Key vector table: `{ keys = { up = "...", down = "...", left = "...", right = "..." } }`.
- Bindings argument is always an array table, even with one binding.

### Action options

- `buffer`: seconds a press remains claimable.
- `threshold` / `releaseThreshold`: analog press/release thresholds with hysteresis (defaults 0.5 and 0.4; invalid if release > threshold).
- `deadzone`: radial for vector actions, scalar for axes (default vector deadzone 0.25).
- `hold`: seconds before status phase becomes `"performed"`.
- `tap`: maximum seconds for a press+release tap.
- `multiTap = { count = 2, window = 0.3 }`.
- `["repeat"] = { delay = 0.35, rate = 0.05 }` because `repeat` is a Lua keyword; reported in `status.repeat`.
- `mods`: required modifier names (string or array), e.g. `{ "ctrl" }`.
- `chord`: another action in the same context that must be down.
- Defaults: `buffer = 0`, `threshold = 0.5`, `releaseThreshold = 0.4` (or `threshold * 0.8` when only `threshold` is supplied), `deadzone = 0.25` for `vector2` and `0` otherwise, `hold = 0`, `tap = 0`, `multiTap.count = 2`, `multiTap.window = 0.3`, `repeat.delay = 0.35`, `repeat.rate = 0.05`.
- Option validation raises on unknown keys, threshold or release threshold outside `0..1`, release threshold greater than threshold, deadzone outside `[0, 1)`, negative hold/tap, non-positive multiTap count/window or repeat rate, and unknown modifier names. A negative `buffer` is clamped to `0`.

`status(name)` fields:

- `phase`: interaction phase `"started"|"ongoing"|"performed"|"canceled"` for hold/tap/multiTap actions, or `nil` when no interaction is active.
- `progress`: interaction progress in `0..1`.
- `heldFor`: seconds since the action most recently went down, or `0` while up.
- `repeat`: repeat ticks generated in the latest update.
- `source`: binding source label that produced the current value, or `nil` while up.
- `buffered`: whether any press is inside the buffer window, same as `input.buffered(name)`.
- `bufferLeft`: seconds remaining for the oldest valid buffered press, or `0` when none is buffered.

Buffers record press timestamps on press edges when `buffer > 0`. Expired entries are pruned in `input.update`; queries and claims also check the current window. `input.clear()` clears device/action runtime state including buffered presses and pointer deltas, but keeps contexts and bindings.

### Contexts

```lua
local menu = input.context("menu", { priority = 50, exclusive = true })
menu:bind("accept", "button", { "scan:return" }, { buffer = 0.2 })
input.push(menu)
-- ...
input.pop(menu)
```

- Default context is always active at lowest priority.
- `input.context(name, options?)` returns/creates the named context and applies `priority`, `exclusive` and `enabled` (defaults `0`, `false`, `true`).
- `input.push(context|name)` activates a context and returns it; `input.pop(context?)` removes the most recently pushed matching context (or the top when omitted) and returns it, or `nil` when none was active.
- Context methods: `bind`, `unbind`, `clear`, `setPriority`, `setExclusive`, `setEnabled`, `getName`.
- Higher priority wins; equal priority uses the newest pushed context; an exclusive context hides lower contexts; disabled contexts stay registered but do not win arbitration.
- Activating a context while a key is held seeds state without a press edge; re-pushing does not leak a phantom press.

### Pointer

- `input.pointer()` returns `{ x, y, dx, dy, down, pressed, released, source }`.
- `source` is `"mouse"` or `"touch"`; transformed synthetic mouse from touch is ignored for duplicate pointer state.
- `input.setPointerTransform(transform?)` (screen → world), `input.getPointerTransform()` returns a copy or `nil` for identity.
- Actions stay in raw device space; only pointer coordinates are transformed. `lovex.render.updatePointerTransform` composes manager and Draw transforms for you.
- ImGui contexts with input enabled automatically suppress game mouse/keyboard/pointer while using them; gamepad is never suppressed; no capture flags are required in game code.

---

## 7. `lovex.viewport`

A canvas plus a camera with an atomic stack.

```lua
local viewport = lovex.viewport.new(320, 180, { cameraMode = "topleft" })
local camera = viewport:getCamera()

camera:setLimits(0, 0, 1000, 2000)
camera:setPosition(120, 80)
camera:setZoom(2)

viewport:push()
-- draw in world coordinates to this viewport's canvas
viewport:pop()
```

- `lovex.viewport.new(width, height, settings?)`: `settings.format?`, `msaa?`, `cameraMode` (`"center"` default or `"topleft"`).
- Viewport: `getWidth()`, `getHeight()`, `setSize(w, h)` (recreates canvas), `getCanvas()`, `getCamera()`, `getCameraMode()`, `push()`, `pop()`.
- `push()` saves graphics state, selects viewport canvas, and applies camera transform; `pop()` restores state. Stack order and graphics stack depth are validated.
- Camera fields: `x`, `y`, `zoom` (positive, default 1), `rotation` (radians).
- Camera methods: `getPosition()`, `setPosition(pos|x,y)`, `getZoom()`, `setZoom`, `getRotation()`, `setRotation`, `setLimits(left, top, right, bottom)`, `clearLimits()`, `getLimits()` (returns nil when unset), `worldToViewport(x,y) -> Vec2`, `viewportToWorld(x,y) -> Vec2`, `getTransform()`, `getInverseTransform()`, `push()`, `pop()`.
- `camera:push()`/`pop()` manage only the transform stack, not canvas selection.
- Limits keep the rotated viewport inside world bounds; oversized views center on the limited axis. All limit values must be finite.
- Alpha mode belongs to the canvas draw call, not to the viewport.

---

## 8. `lovex.render`

Layered z-sorted drawing (`Draw`), screen management with game-resolution canvases (`ScreenManager`), transitions, and pointer composition.

### Draw

```lua
local viewport = lovex.viewport.new(320, 180)
local drawer = lovex.render.newDraw({
    {
        name = "main",
        viewport = viewport,
        pointer = true,
        clear = { 0.05, 0.06, 0.09, 1 },
    },
})

drawer:begin(compositeCanvas)
drawer:add("main", 0, function()
    drawWorld()
end)
drawer:finish() -- returns compositeCanvas
```

- `newDraw(layers?)`: `drawer.layers` is owned by Draw; call `drawer:updateLayers()` after changing layer entries or reassigning the array.
- `begin(compositeCanvas)`: requires a canvas composite; every layer viewport canvas must have the same width/height as composite.
- `add(layerName, fn)` or `add(layerName, z, fn)`: commands stable-sort by finite `z`.
- `finish()`: renders layers in declaration order and composites; returns composite. `abort()` discards; `isActive()` reports frame state.
- `getPointerTransform()`: composite-canvas → world transform for the `pointer = true` layer, or `nil`.
- Draw **never clears the composite canvas itself**; the caller or `ScreenManager` clears it.
- Layer fields:
  - `name` (required, unique), `viewport` (required, its canvas is layer target).
  - `placement` (optional Transform from viewport canvas to composite; default identity).
  - `clear` (color table or `false` to preserve canvas; default clears transparent).
  - `composite` callback `(viewportCanvas, compositeCanvas)`; default draws viewport canvas at `(0,0)`.
  - `pointer = true` on at most one layer; its placement must be invertible 2D affine.
  - `blend = { mode?, alphaMode? }`: default `{ "alpha", "premultiplied" }`; modes requiring premultiplied alpha reject `"alphamultiply"`.
  - `postprocess = lovex.post.Chain`: applied after layer commands, before compositing; retained by reference so later chain mutation works without `updateLayers()`.
- Rendering flow: save state, for each layer `viewport:push()`, clear, run commands, `viewport:pop()`, optional postprocess, then composite target with placement/blend. Errors or unbalanced stacks abort and restore state.
- Draw owns no canvases; a screen typically owns its own Draw and receives the manager/application canvas in `screen:draw(canvas)`.

### ScreenManager

```lua
local manager = lovex.render.newScreenManager({
    canvas = { width = 320, height = 180, filter = "nearest" },
    clear = { 0, 0, 0, 1 },
    fit = { integer = true },
})
manager:switch(screen)

function love.update(dt)
    lovex.input.update(dt)
    manager:update(dt)
    lovex.render.updatePointerTransform(lovex.input, manager, screen.drawer)
end

function love.draw()
    manager:draw()
end
```

- `newScreenManager(settings)`: `canvas` CanvasConfig required (`width`, `height`, optional `format`, `msaa`, `filter`, `wrap`), `clear` default opaque black, `fit` table `{ integer? }` or function `(canvasW, canvasH, windowW, windowH) -> { x, y, scale }`, optional `present(canvas, placement, manager)` replacing default blit.
- Manager owns main canvas and transition from/to canvases. Screens receive `draw(self, canvas)`; manager never inspects a screen's Draw/layers and works with raw `love.graphics` screens.
- Screen hooks: `enter(self, ...)`, `exit(self)`, `suspend(self)`, `resume(self, ...)`, `update(self, dt)` (top screen only, not during transitions), `draw(self, canvas)`.
- API: `push`, `pop`, `replace`, `switch`, `getCurrent`, `get(index)` (1-based bottom), `getSize`, `isEmpty`, `isTransitioning`, `finishTransition`, `getCanvas`, `getPointerTransform`, `update(dt)`, `draw()`.
- Transitions: pass `{ transition = { duration, draw, start?, update?, finish? } }` in screen options. Incoming `enter`/`resume` runs at start; outgoing `suspend`/`exit` deferred until completion. No screen updates or pointer updates occur during transitions. In `draw(ctx)`, `ctx:drawFrom()` and `ctx:drawTo()` render/cache outgoing/target screens once, valid only inside transition `draw`; `ctx` fields include `operation`, `progress`, `elapsed`, `duration`, `interrupted`, `width`, `height`, `from`, `to`. Navigation during a transition interrupts/completes it first.
- Normal frame: `manager:draw()` clears canvas, calls top screen `draw(mainCanvas)`, and presents through fit.

### Pointer composition

- `lovex.render.updatePointerTransform(input, manager?, draw?) -> transform?` composes contributions and calls `input.setPointerTransform(final)`.
- Manager contributes screen/window → manager canvas; Draw contributes composite canvas → world (`cameraInverse * placementInverse`).
- Both: `drawMatrix * managerMatrix`; manager only: screen → canvas; draw only: canvas → world; neither: clears transform.
- `input` normally is `lovex.input`; it must expose `setPointerTransform`.
- With ImGui active, `lovex.input` arbitration is automatic; do not add capture checks.

---

## 9. `lovex.graphics`

Native helpers directly on `lovex.graphics`: ninepatch, sprites, clips, and shared `SpriteDrawSettings`.

### Ninepatch

```lua
lovex.graphics.ninepatch(texture, x, y, width, height, {
    insets = { left = 8, top = 8, right = 8, bottom = 8 },
    mode = "stretch", -- or "tile"
    source = { x = 0, y = 0, w = 48, h = 32 },
})
```

- `insets`: non-negative integer number (all four sides) or table `{ left?, top?, right?, bottom? }`; sums cannot exceed source dimensions.
- `mode`: `"stretch"` default or `"tile"`; tiling repeats at one source pixel per destination unit and clips partial tiles.
- `source`: optional atlas source `{ x?, y?, w?, h? }`; defaults whole texture.
- If destination is smaller than inset sums, side/corner slices compress instead of overlapping.
- Draws one quad with cached shader; uses current transform/color/scissor/blend and restores previous shader (does not compose shaders). Errors on invalid types/fields/out-of-bounds.
- Module-level texture cache is not retained after drawing.

### Sprites and clips

```lua
local Vec2 = lovex.math.Vec2
local sheet = love.graphics.newImage("assets/player.png")
local defaults = { center = Vec2(0.5, 1.0), scale = 2 }

local idle = lovex.graphics.newSprite(sheet, { x = 0, y = 0, w = 16, h = 16 }, defaults)
local walk = lovex.graphics.newClip({
    texture = sheet,
    source = { x = 0, y = 0, w = 16, h = 16 },
    nx = 4,
    ny = 2,
    seq = { 1, 2, 3, 4, 3, 2 },
    duration = 0.12,
    loop = true,
}, defaults)

idle:draw({ x = 100, y = 80, flipX = true })
walk:draw(t, { x = 140, y = 80, rotation = 0.2 })
```

- `newSprite(texture, source?, settings?)`: caches a quad for source rectangle; `source` `{ x?, y?, w?, h? }`, defaults full texture; fields `texture`, `source`, `width`, `height`, method `getQuad()`.
- `sprite:draw(settings?)` merges sparse draw overrides with creation defaults; settings are copied, never retained.
- `newClip(spec, settings?)`: stateless grid clip. `spec` fields:
  - `texture` required; `source` `{ x?, y?, w, h }` required frame size (first frame defaults x/y 0); `nx`, `ny` positive integers; `seq?` 1-based frame order in `1..nx*ny`, default row-major `1..nx*ny`; `duration` positive finite seconds per step; `loop?` default false.
- Grid frames are row-major, starting at 1 top-left. `seq` values can repeat/omit for pingpong/hold patterns.
- `clip:draw(t, settings?)`: selects step `floor(t / duration)` from `seq`; non-loop clamps, loop wraps modulo `clip:totalTime() = #seq * duration`.
- `SpriteDrawSettings` fields: `x`, `y`, `center` (must be `lovex.math.Vec2`, default `Vec2(0.5, 0.5)` relative pivot), `rotation` radians, `scale` number or Vec2, `flipX`, `flipY`. All numeric values finite; unknown fields error.
- Resolution order: engine defaults → creation table copy → sparse draw table. `center = Vec2(0,0)` is top-left, `Vec2(1,1)` bottom-right; values outside 0..1 allowed.
- Draw transform composes as `active * local` and matches `love.graphics.draw` conventions; uses active color/render state.

---

## 10. `lovex.text`

Native rich text wrapping, alignment, styled spans, and typewriter animation.

```lua
local font = love.graphics.newFont("assets/fonts/Pixellari.ttf", 24)
local style = lovex.text.style
local white = { color = { 1, 1, 1, 1 } }
local red = style.color({ 1, 0.35, 0.35, 1 })

local rendered = lovex.text.render({
    { "When ", white },
    { "cursed", red },
    { " you are unable to stand on platforms.", white },
}, 250, 2, font, "left")

rendered:draw(10, 20)
local bottom = 20 + rendered:height()
```

### Spans and styles

- Each span is a **list** `{ text, style? }`: element 1 is a UTF-8 string, element 2 optional. Named fields like `text = "..."` or extra entries error.
- Style can be:
  - A function `f(text, x, y)` that draws that slice with active graphics state/font/color (usually `lovex.text.style.*` or custom).
  - A compatibility table `{ color = { r, g, b, a? }, ...extra }`, color components 0..1 positional or named; default white. Table styles are copied into rendered snapshots and drawn through cached `TextBatch`es.
- Style factories:
  - `lovex.text.style.color(color)` — draws using color and active graphics state.
  - `lovex.text.style.wave({ amplitude? = 2, wavelength? = 24, speed? = 1, phase? = 0 })` — vertical sine offsets per shaped glyph center x; uses `love.timer.getTime()` when drawn through `RenderedText`; preserves shaping/kerning/ligatures/span width.
  - `lovex.text.style.shake({ amplitude? = 2, speed? = 30, seed? = 0 })` — deterministic per-glyph/tick/seed offsets; preserves shaped geometry; tick capped.
  - Params are validated: amplitude >= 0 finite, wavelength > 0, speed >= 0 finite, phase/seed finite, unknown keys error.
- Style functions shape each span once during draw with active font and offset actual glyph vertices; function-style lines are drawn span-by-span (no justify stretching).

### Wrapping and layout

- `lovex.text.render(spans, width, lineGap, font, align?) -> RenderedText`
  - `width` > 0 finite; `lineGap` >= 0 finite; `font` must be `love.graphics.Font`; `align` defaults `"left"`.
  - `align`: `"left"`, `"center"`, `"right"`, `"justify"`.
- Spans concatenate into one stream before wrapping; style boundaries never create word breaks.
- Greedy wrapping at spaces; trailing spaces at wrapped line ends are dropped; over-wide words split by Unicode codepoint; explicit `\n` preserves empty lines; a trailing newline creates a final empty line.
- Empty `spans` returns no lines and height 0.
- `justify` distributes extra width across spaces on non-final wrapped lines (not followed by newline); final/newline-terminated lines stay left. Function-style lines remain left-aligned.
- Height: `(lines - 1) * (lineHeight + lineGap) + lineHeight`, or 0 empty.

### `RenderedText`

Fields: `lines`, `width`, `lineGap`, `align`, `font`, `lineHeight`; methods `height()`, `draw(x, y, mode?)`, `typewriter(charsPerSec)`.

- `lines` returns fresh arrays of `{ y, width, height, spans = { { text, style, y }, ... } }`; snapshots copy table styles; mutating returned tables never changes layout/cache.
- `rendered:draw(x, y, mode?)`:
  - Draws cached lines using active transform/color/shader/blend/scissor; does not alter canvas/color/transform.
  - `mode` anchors the rendered layout box (`rendered.width` × `rendered:height()`) at `(x, y)`. Values: `"topleft"` (default), `"top"`, `"topright"`, `"left"`, `"center"`, `"right"`, `"botleft"`, `"bot"`, `"botright"`.
  - Function-style draws temporarily set layout font and restore previous font; errors clean up state.
- `rendered:typewriter(charsPerSec) -> AnimatedText`:
  - `charsPerSec` is a non-negative finite number of characters per second.
  - At `time == 0` the first character is visible; character `n` appears at `(n - 1) / charsPerSec`.
  - Negative time shows none; time past the final character shows all. `charsPerSec == 0` shows everything immediately for non-negative time.
  - Views keep original wrap width, line positions, alignment, line height and full `height()`; `lines` spans are truncated to visible Unicode codepoints. Repeated times with same visible count return cached `RenderedText`; partial-line draw batches are cached.
- `AnimatedText` is callable `animated(time)` or `animated:render(time)`; invalid non-finite time errors.
- `lovex.text.newAnimated(fn)` wraps a custom Lua function `time -> RenderedText`; function must return a `RenderedText` or errors.

---

## 11. `lovex.post`

Shader-agnostic post-processing over canvases. All color/blend math lives in shader code.

```lua
local glow = lovex.post.effects.glow({ minLuma = 0.7, strength = 1 })
local scan = lovex.post.effects.scanlines({ opacity = 0.25 })
local chain = lovex.post.newChain({ effects = { glow, scan }, filter = "nearest" })

function love.draw()
    local out = chain:apply(gameCanvas, { width = 960, height = 540 })
    love.graphics.setBlendMode("alpha", "premultiplied")
    love.graphics.draw(out, 0, 0)
end
```

- `lovex.post.newEffect({ name, shader, params? }) -> Effect`:
  - Custom single-pass shader using standard `effect()` entry.
  - Each param key must match an active scalar or vec2/vec3/vec4 float uniform; values numbers or 2-4 number arrays.
  - Params read/write as `effect.paramName`; invalid/unknown writes error. `effect.enabled` boolean default true; `effect.name` read-only.
- `lovex.post.newChain({ effects?, filter?, format?, clear? }) -> Chain`:
  - `filter`: `"nearest"` default or `"linear"`; `format` default `"normal"`; `clear` 3-4 color values default transparent.
  - Owns lazy cached canvases, saves/restores caller graphics state on success/error.
- `chain:apply(source, { width?, height? }?) -> Texture`: target defaults to source size; returns lazy-owned output canvas valid until next apply. Enabled effects run in order. Source filter used for initial copy; chain filter used for owned canvases. Targets premultiplied RGBA; no gamma/sRGB conversion in chain.
- `chain:add(effect)`, `chain:getEffect(name)`.
- Predefined effects (constructors under `lovex.post.effects`, each returns mutable `Effect`):
  - `glow({ minLuma = 0.7, strength = 1 })`: luminance threshold + separable Gaussian blur radius capped at 16 px + additive combine; `minLuma` 0..1, `strength` >= 0 (output pixel sigma).
  - `chromaSep({ angle = 0, radius = 0.3 })`: RGB channel separation; angle radians, radius >= 0 output pixels.
  - `scanlines({ width = 2, phase = 0, thickness = 0.8, opacity = 0.3, color = {0,0,0} })`: `width` > 0 half-period output pixels, `phase` radians, `thickness` > 0 exponent, `opacity` 0..1, `color` 3 channels 0..1.
  - `phosphor({ strength = 0.18 })`: three-column RGB phosphor mask; strength 0..1.
  - `filmGrain({ strength = 0.08, size = 1, seed = 0 })`: additive hash grain; strength >= 0, size >= 1 output pixels, seed finite; caller advances seed for animation.
- Use `chain:apply` in a `ScreenManager` `present(canvas, placement)` callback or on a layer's `postprocess` field. A layer chain runs automatically before compositing.

---

## 12. `lovex.gui`

Two APIs: declarative self-contained forms (`lovex.gui.simple`) and opt-in raw Dear ImGui contexts (`lovex.gui.imgui`). Both use the engine's screen-space LÖVE renderer and native input watcher; no separate ImGui renderer backend is required.

### Simple forms

```lua
local form = {
    "Audio",
    { "Master volume", { "slider", min = 0, max = 1, value = 0.8 }, "volume" },
    { "Mute", { "checkbox" }, "muted" },
    { "Quality", { "combo", items = { "Low", "Medium", "High" }, value = 2 }, "quality" },
    lovex.gui.simple.separator(),
    { "Status", "ready" },
}

local gui = lovex.gui.simple.new({ theme = "dark", fontSize = 16 })
local values

function love.update(dt)
    lovex.gui.update(dt)
    values = gui:form(form, { id = "settings", title = "Settings", x = 16, y = 16, width = 380 })
end

function love.draw()
    drawGame()
    lovex.gui.render()
end
```

- `lovex.gui.simple.new(settings?)`: owns context/input/font atlas; settings `theme` `"dark"`/`"light"`, `font` filesystem path, `fontSize` positive finite default 16, `input` boolean.
- Global lifecycle:
  - `lovex.gui.update(dt?)` in `love.update`: begins frames/processes input for all live simple GUI instances; `dt` positive finite default 1/60.
  - `lovex.gui.render()` in `love.draw` after game content: ends frames and draws all submitted forms to root canvas, preserving graphics state.
  - `gui:form(table, settings?) -> values` submits one form; values table persists natively per `id` and variable name.
- Form settings: `id` default `"default"` (unique per frame), `title`, `x`, `y`, `width`, `height`, `collapsed`, `open`, `values?` (read-only overrides for this call).
- Row formats:
  - `"text"`: full-width static text.
  - `{ label, text }`: label + static value.
  - `{ label, controlSpec, varName }`: label + control, returns value under `varName`; `controlSpec` is `{ "control", ...options }`; string shorthand `"checkbox"` equals `{ "checkbox" }`.
  - `lovex.gui.simple.separator()`.
- Controls and required/optional options:
  - `checkbox`: boolean, optional `value=false`.
  - `slider`: number, required `min`, `max` with min<max; optional `format`, `value=min`.
  - `sliderInt`: integer, required integer `min`, `max`, min<max; optional format/value.
  - `drag`: number, required `min`, `max`, `speed>0`; optional format/value.
  - `inputInt`: integer, optional `step=1`, `fastStep=100`, `value=0`.
  - `inputFloat`: number, optional `step=0`, `format="%.3f"`, `value=0`.
  - `inputText`: string, optional `value=""`.
  - `inputTextMultiline`: string, optional `width=0`, `height=0`, `value=""`.
  - `combo`: integer 1-based, required non-empty string array `items`, optional `height`, `value=1`.
- Schema/values/options validate before drawing; duplicate variable names in a frame error; all controls validate types and ranges.

### Raw ImGui contexts

```lua
local gui = lovex.gui.imgui.new({ fontSize = 16, theme = "dark", input = true })

function love.update(dt)
    gui:beginFrame(dt)
    if gui:beginWindow("Tools", { x = 16, y = 16, width = 320, height = 240 }) then
        gui:text("Runtime tools")
        if gui:button("Pause") then paused = not paused end
        local changed, speed = gui:slider("Speed", speed, 0, 10)
    end
    gui:endWindow()
end

function love.draw()
    drawGame()
    gui:render()
end
```

- `lovex.gui.imgui.new({ font?, fontSize?=16, theme?="dark"|"light", input?=true }) -> Context`.
- Lifecycle: `beginFrame(dt?=1/60)` starts frame/processes raw SDL input; widgets between beginFrame and render; `render()` ends frame and draws to root canvas with identity screen projection, preserving game graphics state. `isFrameActive()`, `setInputEnabled(bool)`, `isInputEnabled()`, `getDisplaySize()`.
- Screen-space only; ignores active camera/canvas/transform for drawing. Each context owns its own ImGui state/font atlas. No docking, multi-viewports, `imgui.ini` persistence, or user texture widgets.
- Windows/containers: `beginWindow(title, options?)` returns visible/open; always pair `endWindow`. Options include `x`, `y`, `width`, `height`, `open`, `collapsed`, `always` (applies position/size/collapsed every frame for fixed layouts), `autoResize`, `noTitleBar`, `noResize`, `noMove`, `noCollapse`, `noBackground`, `noScrollbar`, `noScrollWithMouse`, `alwaysVerticalScrollbar`, `horizontalScrollbar`, resize and padding flags. `beginChild(id, width?, height?, options?)`/`endChild`; `beginGroup`/`endGroup`; `beginDisabled(bool?=true)`/`endDisabled`.
- Text/layout: `text`, `textWrapped`, `textColored`, `labelText`, `bulletText`, `separator`, `separatorText`, `spacing`, `newLine`, `sameLine`, `dummy`, `indent`, `unindent`, `alignTextToFramePadding`, `setNextItemWidth`, `pushItemWidth`/`popItemWidth`, `pushTextWrapPos`/`popTextWrapPos`, `pushStyleColor`/`popStyleColor`, `setTooltip`.
- Widgets: `button`, `smallButton`, `invisibleButton`, `checkbox`, `radioButton`, `slider`, `sliderInt`, `drag`, `inputInt`, `inputFloat`, `inputText`, `inputTextMultiline(label, value, width?, height?, readOnly?)` (readOnly disables edits), `combo`, `selectable`, `progressBar`, `collapsingHeader`, `treeNode`/`treePop`, `beginMenuBar`/`endMenuBar`, `beginMainMenuBar`/`endMainMenuBar`, `beginMenu`/`endMenu`, `menuItem`, `plotLines`, `plotHistogram`, `colorEdit`.
- `colorEdit(label, color, options?) -> changed, color` shows swatch + picker popup; options include `alpha` (default true), `inputs` (default true; `false` hides inline RGB fields), `picker` (default true), `width`; returns fresh color table. Color names/fields are 0..1.
- Input arbitration is automatic for `lovex.input`; no capture queries. Mouse/keyboard used by ImGui suppresses game actions and pointer for that device class; gamepad is never suppressed. After release, keyboard requires fresh press; no synthetic press or pointer delta jump. Raw `love.*` callbacks are untouched.

---

## 13. `lovex.tiled`

Loads Tiled JSON maps (`.tmj`) with embedded tilesets and draws tile layers. Objects remain plain Lua tables.

```lua
local map = lovex.tiled.load("assets/maps/level.tmj")
print(map.width, map.height, map.tilewidth, map.tileheight)

local terrain = map:getLayer("terrain")
terrain:draw(0, 0)
-- or terrain:draw(x, y, scale) / terrain:draw(transform)

for _, layer in ipairs(map.layers) do
    if layer.type == "objectgroup" then
        for _, obj in ipairs(layer.objects) do
            print(obj.name, obj.class, obj.x, obj.y)
        end
    end
end
```

- Export from Tiled: File → Export As → JSON, **Embed tilesets** enabled; command line `tiled --export-map json --embed-tilesets map.tmx map.tmj`.
- `lovex.tiled.load(path)` opens via `love.filesystem`; images decode via `love.image` and upload via `love.graphics`, so graphics must exist.
- Tileset textures are cached per resolved image path and shared across maps; quads are per-map/per-tileset. Cache clears when graphics generation changes or module reloads; entries refresh if file metadata changes. `lovex.tiled.clearTextureCache()` forces re-decode for later loads (existing maps keep references).
- Map fields: `width`, `height`, `tilewidth`, `tileheight`, `layers` (draw order, groups flattened), `tilesets` (ordered firstgid), `properties` (typed table). Methods: `getLayer(name)` (nil if absent), `getLayers()`, `getTilesets()`, `getProperties()`, `getWidth()`, `getHeight()`, `getTileWidth()`, `getTileHeight()`.
- Layer shared fields: `name`, `type` (`"tilelayer"`/`"objectgroup"`), `class`, `visible`, `opacity` (multiplied through groups), `offsetx`, `offsety` (includes group offsets), `properties`.
- TileLayer adds: `width`, `height`, `data` (raw global tile IDs with Tiled flip bits), methods `draw()`, `draw(x, y)`, `draw(x, y, scale)`, `draw(transform)`. Honors visible, opacity, offsets, horizontal/vertical flips; hidden layer draws nothing; transform composes with active graphics transform and color is restored.
- ObjectLayer adds `objects` in Tiled order; object positions are top-left pixels including layer offset. Object fields: `id`, `name`, `class`, `x`, `y`, `width`, `height`, `rotation` degrees, `point`, `ellipse`, `gid`, `polygon` (`{ x, y }[]` relative), `polyline`, `text?` (see below), `visible`, `properties`.
- Text object fields: `text`, `fontfamily`, `pixelsize`, `wrap`, `bold`, `italic`, `underline`, `strikeout`, `kerning`, `halign`, `valign`, `color?` (Tiled `#RRGGBB`/`#AARRGGBB` converted to `0xRRGGBBAA`).
- Tileset fields: `name`, `firstgid`, `tilewidth`, `tileheight`, `tilecount` (fitted from image dimensions), `image` (`love.graphics.Texture`); methods `getName`, `getFirstGid`, `getTileWidth`, `getTileHeight`, `getTileCount`, `getImage`.
- Groups are flattened into `map.layers` in draw order with inherited offset, multiplied opacity and combined visibility.
- Custom properties keep their Tiled JSON type (boolean/number/integer/string).
- Refused maps (load error): non-orthogonal orientation, infinite maps, external tilesets, image smaller than one tile, tile layer data length mismatch, diagonal/hexagonal flips, unsupported layer types.

---

## 14. `lovex.json`

Strict JSON for Lua values and `love.filesystem` files.

```lua
local data = {
    name = "player",
    hp = 100,
    items = { "sword", "shield" },
    emptyArray = lovex.json.array({}),
    emptyObject = lovex.json.object({}),
    nothing = lovex.json.null,
}
lovex.json.write("save.json", data, { pretty = true })
local loaded = lovex.json.read("save.json")
```

- `lovex.json.encode(value, { pretty?=false, indent?=2, sortKeys?=true }) -> string`; `indent` 0..32.
- `lovex.json.decode(text) -> value`; `lovex.json.read(path)`; `lovex.json.write(path, value, options?) -> true` (exact bytes through `love.filesystem`).
- Mapping:
  - `nil` at top level encodes `null`; table entries cannot be nil.
  - `lovex.json.null` is a singleton sentinel; decodes JSON `null` to it; `tostring` is `"null"`; identity equality.
  - Booleans, strings (UTF-8, JSON escaped), numbers; integers stay integers, floats preserve decimal/exponent form.
  - Tables with contiguous keys `1..n` encode arrays; string-keyed tables encode objects; empty tables default to objects; use `lovex.json.array({})` / `lovex.json.object({})` to mark empties. Decoded empties retain the marker for round-trips.
- `sortKeys` defaults true for deterministic byte order.
- Errors: non-finite numbers, cycles, invalid UTF-8, mixed/sparse keys, unsupported Lua types; parse errors include line/column; nesting limit 512.

---

## 15. `lovex.array`

Typed native contiguous arrays with strict 1-based indexing.

```lua
local a = lovex.array.newIntArray(4, 0) -- [0,0,0,0]
a[1] = 5
local b = lovex.array.newFloat64Array({ 1.5, 2.5 })
local points = lovex.array.newVec2Array(100, lovex.math.Vec2(0, 0))
```

- Constructors: `newIntArray` (int32), `newInt64Array`, `newFloat64Array`, `newBoolArray` (bit-packed), `newVec2Array`, `newVec3Array`, `newVec4Array`.
- Each accepts `(count?, fill?)` or a contiguous Lua sequence to copy. Vector fill values use matching `VecN`; vector reads return fresh `VecN` snapshots.
- `#array` and `array[i]` use 1..#array; indices are strict (no growing via writes, no holes/extra keys in constructors).
- Methods: `getLength()`, `resize(count, fill?)` (preserves existing elements, defaults fill zero/false), `fill(value)`, `clear()`, `copy()`, `toTable()`.
- Integer arrays reject non-integers/out-of-range; bool arrays require booleans; vector arrays require matching width.

---

## 16. `lovex.random`

Deterministic generators; same flavor/seed give identical sequences on desktop and web.

```lua
local rng = lovex.random.RNG("default", 12345)
local roll = rng:integer(1, 6)
local card, index = rng:choice(deck)
local shuffled = rng:shuffled(deck)
```

- `lovex.random.RNG(flavor, seed?)`; flavors:
  - `"fast"` — Xoshiro128** (32-bit values, high-volume cosmetic sampling).
  - `"default"` — Xoshiro256** (64-bit integers, general gameplay).
  - `"secure"` — ChaCha20 (cryptographic, deterministic stream).
- Omitting seed uses OS entropy (intentionally not reproducible). `rng:seed(seed)` resets stream; `rng:flavor()` returns canonical name.
- Methods:
  - `random()` in `[0, 1)` from 53 explicit bits; `random(min, max)`; `integer(min, max)` inclusive unbiased via rejection sampling; `bool(chance=0.5)`; `sign()` -1/1; `direction()` unit `Vec2`.
  - `choice(array) -> value, index?` (nil, nil for empty); `choice(array, probs) -> value, index?` with relative non-negative weights (need not sum to 1).
  - `shuffle(array)` in-place Fisher-Yates returns array; `shuffled(array)` returns copy.
- Integers are unbiased; floats never use a C++ distribution.

---

## 17. `lovex.util`

Pure tables/strings, placement, colors, and state machines.

### Tables and strings

- Shallow: `copy(t)`, `merge(target, source)`, `defaults(target, source)` (fill missing keys; returns target).
- `keys(t)`, `values(t)` (arrays, unspecified order), `size(t)`, `contains(array, value)`, `index_of(array, value) -> index?`, `remove_value(array, value) -> boolean` (first match, preserves order), `append_all(target, source)`.
- Strings: `split(s, separator)` literal separator (empty fields preserved; empty separator errors), `join(array, separator)` converts with tostring, `trim(s)` ASCII whitespace, `starts_with`, `ends_with`.

### Screen placement

- `fit(contentW, contentH, containerW, containerH, { integer? = false }) -> Fit` with `x`, `y`, `scale`, `width`, `height` (uniform centered fit; integer floors scale with minimum 1).
- `screenToCanvas(x, y, fit) -> Vec2`, `canvasToScreen(x, y, fit) -> Vec2`, `screenToCanvasTransform(fit) -> love.math.Transform`.

### Colors

- `hexToColor(hex) -> { r, g, b, a }`: parses `#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa` (leading `#` optional), 0..1 output.
- `colorToHex({ r, g, b, a? }) -> string`: lowercase `#rrggbb`, or `#rrggbbaa` if alpha < 1.
- `srgbToLinear(valueOrTable)` and `linearToSrgb(valueOrTable)`: channel number or color table; tables return fresh `{ r, g, b, a }`; alpha unchanged; non-finite/errors validate.

### StateMachine

```lua
local machine = lovex.util.StateMachine.new({
    initial = "idle",
    historySize = 4,
    states = {
        idle = {
            enter = function(self, machine, tag) self.tag = tag end,
            update = function(self, machine, dt) end,
            exit = function(self, machine) end,
        },
        attack = { update = function(self, machine, dt) end },
    },
}, "initial-tag")

machine:switch("attack")
machine:update(dt)
```

- `StateMachine.new(definition, ...)` calls initial state's optional `enter(self, machine, ...)`.
- States are plain tables with optional `enter`, `update(self, machine, dt, ...)`, `exit(self, machine)` hooks; non-nil hooks must be functions (including via metatable).
- `switch(name, ...)`: exits old, pushes old name into history, changes current, enters new; returns self. `update(dt, ...)`; `getCurrent()`, `getHistory()` (copy, newest first, bounded), `getRecent(distance?)` (default 0 = previous; nil out of range).
- `historySize` default 4 positive integer; `states` non-empty string-key map; `initial` existing state name; `switch` inside enter/exit errors; `switch` inside update allowed immediately; hook errors propagate.

---

## 18. `lovex.tween`

Pure easing functions `(t) -> number` for progress in `[0, 1]`; input is not clamped.

- `linear`
- Families with `In`, `Out`, `InOut`: `quad`, `cubic`, `quart`, `quint`, `sine`, `expo`, `circ`, `back`, `elastic`, `bounce`
  - Function names: `quadIn`, `quadOut`, `quadInOut`, `cubicIn`, ..., `bounceInOut`.
- Standard Penner formulas; endpoints 0→0 and 1→1; `back`/`elastic` overshoot.

---

## 19. `lovex.debug`

Support-only debugging: no automatic callback wrapping or game-loop ownership. Most features work on desktop and web; the HTTP server and terminal REPL are desktop-only.

### Pretty printing, logging, assertions

```lua
lovex.debug.info("loaded", { map = "level1", entities = 12 })
lovex.debug.assert(player.hp > 0, "player dead", player)
lovex.debug.setLevel("warn")
lovex.debug.setSink(function(line) print("[game] " .. line) end)
```

- `pretty(value, options?) -> string`: nested tables with cycle detection, sorted keys, string quoting. Options: `depth` default 3 (0..512), `maxItems` 64, `maxString` 256, `sorted` true, `compact` false.
- `pp(value)`, `log(level, ...)`, `trace/info/warn/error(...)`, `error(...)` (logs, optionally enters REPL, then raises), `assert(condition, message?, ...)` (pass-through returns arguments; failure logs with stack, optionally REPL, raises), `call(fn, ...)` (pcall-style; logs failures and optionally enters REPL; returns false + error).
- Levels: `"trace"`, `"info"`, `"warn"`, `"error"`, plus `"off"` filter; `setLevel`, `getLevel`, `setSink(fn?)` (nil restores print).
- `traceback(level?)`.
- Log ring stores entries `{ id, time, frame, level, message?, data?, stack? }`; primitive args tab-separated, tables pretty-printed, structured data copied.

### Clock, traces, spans

- `debug.update(dt)` is the single integration tick: advances clock/frame, handles auto sample timing, pumps server. Call once per frame if using debug server/capture/UI.
- `getTime()`, `getFrame()`.
- `beginSpan(name, { category?, fields? })`, `span(name, { category?, fields? }, fn, ...)` (returns fn results; marks error on throw), `event(name, { category?, fields? })`.
- Span methods: `finish(fields?)` (twice errors), `getElapsed()`, `isFinished()`.

### Providers and questions

- `provide(name, fn, { description?, group? })`: registers state provider returning serializable value; duplicate names error; `unprovide(name)`.
- `question(name, fn, { description?, args? })`: registers live question callback; `unquestion(name)`; `ask(name, args?)` invokes directly; callback errors raise.
- Providers/questions execute on main thread; inspect via UI/server.

### Captures

- `startCapture(options?) -> Capture`: starts active capture and takes initial snapshot labeled `"start"`; errors if active. Options: `name?`, `providers?` (`"all"` or string array), `autoSample?`, `sampleEvery?` (>=1), `maxSamples?` (>=1), etc.
- Capture methods: `snapshot(label?) -> index`, `finish(reason?) -> Capture`, `isActive()`, `getId()`, `getSummary()`, `getSample(index)`, `getData()`.
- `endCapture(capture?)`, `isCapturing()`, `getActiveCapture()`, `getCapture(id)`, `listCaptures()`, `removeCapture(id)`.
- Snapshot values store provider outputs and per-provider errors; logs/traces captured according to options. Finished captures kept in bounded history; active removal errors.
- Summary fields include id/name/reason/startedAt/duration/frameStart/etc.; data includes samples, logs, traces.

### REPL and breakpoints

- Desktop terminal REPL enables via `lovex.debug.REPL.enable(settings?)` (`input`, `output`, `color`, `breakOnAssert`, `breakOnError`); `disable()`, `isEnabled()`, `enter(level?)`.
- `lovex.debug.breakpoint(label?, condition?)`: logs breakpoint and pauses at caller when REPL enabled; false condition no-op.
- `setBreakOnAssert(bool)`, `setBreakOnError(bool)`.
- REPL supports `s`/`n`/`f` stepping, frame inspection, expression/statement evaluation, `q`/EOF exits via normal `love.event.quit`; preserves game debug hooks. Web/headless does not block.

### Debug UI

- `lovex.debug.UI.enable(settings?)` enables ImGui debug panel (`imgui?` attached context, otherwise owned context with `font`, `fontSize`, `theme`, `input`, `window` settings); `disable()`, `isEnabled()`, `setVisible(bool)`, `isVisible()`, `toggle()`, `draw()` (attached mode), `beginFrame(dt)`/`render()` (owned mode).
- Panels inspect logs, spans/events, providers, questions, captures/diffs, and server status. Optional, disabled by default.

### HTTP inspection server

- `lovex.debug.startServer(settings?) -> Server`; desktop only (web raises clear error). Non-blocking, pumped by `debug.update(dt)`.
- Settings defaults: `host = "127.0.0.1"` (`"localhost"`/`"0.0.0.0"` allowed; `0.0.0.0` requires `allowRemote = true`), `port = 0` (0–65535), `maxClients`, `maxBodyBytes`, etc.
- Security validation: Host header must match loopback/allowed host; POST requires `Content-Type: application/json`; cross-origin requests rejected; no wildcard CORS; no arbitrary Lua eval endpoint.
- `server:getURL()`, `getPort()`, `isRunning()`, `stop()`.
- Endpoints (JSON):
  - `GET /api` status/version/endpoint list; `GET /api/status`.
  - `GET /api/providers`, `GET /api/questions`.
  - `GET /api/state?provider=&path=`.
  - `POST /api/ask { question, args? }`.
  - `GET/POST /api/captures`, `GET/DELETE /api/captures/:id` (delete active → 409), `GET /api/captures/:id/samples/:index?path=`, `POST /api/captures/:id/snapshots`, `GET /api/captures/:id/diff?from=&to=&path=`, `POST /api/captures/:id/stop`.
  - `GET /api/logs`, `GET /api/traces` with query filters (`level`, `category`, `afterId`, `limit` 1–1000, etc.).
- Errors are JSON/text with status codes; request bodies bounded; server shutdown changes don't crash active requests.

---

## 20. Developer widgets

- Lua widget sources are embedded under `widgets/<name>/`; C++ host adds UI/embedding APIs. Widgets never load the target project's `conf.lua` or `main.lua`.
- CLI: `love --widget` prints catalog with colors; `love --widget list` prints names; `love --widget <name> [FOLDER]` or `love --widget=<name> [FOLDER]` runs it. Optional `FOLDER` is an asset folder (not necessarily a game).
- First widget: `particles` — particle editor with built-in default sprite, live `love.graphics` particle preview, project file browser, and `ParticleSystemConfig` Lua export. Export is read-only cached; missing assets error clearly.
- After editing source files under `love/widgets/`, rerun CMake (embedding uses `CONFIGURE_DEPENDS`).

---

## 21. Gameplay recipes and integration patterns

### Screen stack with own Draw

```lua
local manager = lovex.render.newScreenManager({
    canvas = { width = 320, height = 180, filter = "nearest" },
    fit = { integer = true },
})

local play = {}
function play:enter() self.drawer = self.drawer or lovex.render.newDraw() end
function play:draw(canvas)
    local d = self.drawer
    d:begin(canvas)
    d:add("world", 0, function() drawWorld() end)
    d:add("ui", 100, function() drawUi() end)
    d:finish()
end

manager:switch(play)

function love.update(dt)
    lovex.input.update(dt)
    manager:update(dt)
    local screen = manager:getCurrent()
    if screen and not manager:isTransitioning() then
        lovex.render.updatePointerTransform(lovex.input, manager, screen.drawer)
    end
end

function love.draw()
    manager:draw()
end
```

- Manager's `canvas` is game resolution; presentation scales to window.
- Screens own their Draw layers/canvases; manager never reads Draw internals.
- Do not update pointer transforms during transitions.

### Collision movement with AABB

`lovex.aabb` no longer owns sliding; games implement movement/response from `body:query`.

```lua
local world = lovex.aabb.newWorld("bvh")
local player = world:newBody(lovex.aabb.AABB(0, 0, 12, 16), { layer = 1, mask = 2 })
local wall = world:newBody(lovex.aabb.AABB(64, 0, 16, 80), { layer = 2, mask = 1 })

local function moveAndSlide(body, displacement)
    local remaining = displacement
    for _ = 1, 8 do
        if remaining.x == 0 and remaining.y == 0 then return end
        local hits = body:query(remaining)
        local minTime = math.huge
        for _, hit in ipairs(hits) do
            local n = hit.normal
            if n and n.x * remaining.x + n.y * remaining.y < 0 then
                minTime = math.min(minTime, hit.time)
            end
        end
        if minTime == math.huge then
            body:setPosition(body:getPosition() + remaining)
            return
        end
        if minTime > 0 then
            body:setPosition(body:getPosition() + remaining * minTime)
        end
        local left = remaining * (1 - minTime)
        for _, hit in ipairs(hits) do
            local n = hit.normal
            if n and hit.time <= minTime + 1e-9 then
                local into = n.x * left.x + n.y * left.y
                if into < 0 then left = left - n * into end
            end
        end
        remaining = left
    end
end
```

- Ignore corner hits (`hit.normal == nil`) for tangential sliding across adjacent floor tiles; use `overlapX`/`overlapY` and `startedOverlapping` to detect penetration and resolve initial overlaps.
- Process all simultaneous hits at the earliest time; `mergeEarliest` gives a shortcut when all clustered faces share one normal.
- Layer indices are 0..31; build with `lovex.aabb.layer(...)`.

### Typewriter tutorial panel

```lua
local rendered = lovex.text.render(spans, 250, 2, font, "left")
local typed = rendered:typewriter(30) -- 30 characters/second
local elapsed = 0

function love.update(dt)
    elapsed = elapsed + dt
end

function love.draw()
    love.graphics.setColor(1, 1, 1, 1)
    typed:render(elapsed):draw(7, 179, "topleft")
end
```

- `typed:render(elapsed)` returns cached partial views; at `charsPerSec == 0` all chars show for `elapsed >= 0`.
- Use `rendered:height()` to advance layout below wrapped text; use draw modes (`"center"`, `"topright"`, etc.) instead of manual width math.

### Post-processing layer

```lua
local glow = lovex.post.effects.glow({ minLuma = 0.7, strength = 1 })
local chain = lovex.post.newChain({ effects = { glow }, filter = "nearest" })

local drawer = lovex.render.newDraw({
    { name = "main", viewport = gameViewport, postprocess = chain },
})
```

- Mutate `glow`/`chain` effects at runtime without calling `updateLayers()`; Draw holds the chain by reference.
- Call `chain:apply(canvas)` manually when you need the returned owned canvas (present or draw yourself).

### Save data with JSON

```lua
local save = { version = 1, settings = { volume = 0.8 }, seen = lovex.json.array({}) }
lovex.json.write("save.json", save, { pretty = true, sortKeys = true })
local loaded = lovex.json.read("save.json")
```

- Files go through `love.filesystem` save directory; on web, writes persist browser storage where available.

### Forms and ImGui

- Use `lovex.gui.simple` for settings/debug controls without learning ImGui; call `lovex.gui.update(dt)` in `love.update` and `lovex.gui.render()` at the end of `love.draw`.
- Use `lovex.gui.imgui` directly for custom tools; remember `beginWindow`/`endWindow` pairing and call `render()` after all widgets.
- Input priority over `lovex.input` is automatic; don't write capture gates.

---

## 22. Pitfalls and conventions checklist

- **Fonts and text:** render text with a captured `love.graphics.Font`; `RenderedText` draws with that font and does not rely on active `getFont()`. Table style colors are multiplied by active graphics color; `style.color` uses active graphics state. Function-style text uses active transform/shader/color and temporarily sets layout font.
- **Text spans:** use `{ "text", style? }` lists; `{ text = ..., style = ... }` errors.
- **Draw:** call `begin` with a composite canvas; call `finish` or `abort`; clear composite yourself or via ScreenManager. `clear=false` preserves layer canvas contents. `updateLayers()` after changing `layers` or layer entries.
- **Viewport stack:** every `viewport:push()` needs matching `pop()`; errors can abort Draw frames and restore state.
- **Pointer:** update input once per tick; compose pointer transforms via `lovex.render.updatePointerTransform`; don't update during ScreenManager transitions.
- **AABB bodies:** keep Lua references; GC removes detached bodies. Sweeps report closed intersections, including initial touches; corner contacts and started overlaps have no unique normal. Queries test the moving mask against other bodies' layers only; `intersection` excludes zero-area touches.
- **Input:** bind physical keys with `scan:`; options validate (e.g. `releaseThreshold <= threshold`); use `["repeat"]` table key; call `input.update(dt)`.
- **Post:** shader-agnostic; use premultiplied alpha; parameters validated; glow radius caps at 16 px; `Chain` output owned until next `apply`.
- **ImGui:** beginFrame/render pairing; widgets only inside frames; screen-space root canvas; no docking/ini/viewports; simple forms require global update/render order.
- **Debug:** call `debug.update(dt)` for server/capture auto behavior; server loopback-only unless `allowRemote=true`; no arbitrary Lua eval endpoint; REPL desktop-terminal-only; UI disabled by default.
- **Web:** no threads/FFI/LuaJIT; GLSL ES 3; package folder to include assets; standalone `.lua` warns about missing siblings; local `love --web` serves until Ctrl-C; test fullscreen in a normal browser session.
- **Build:** after editing `love/src` or widgets, rebuild with `./build.sh desktop`; after moving/adding test directories rerun CMake/configure via build script; stale `build/love` processes can cause `Killed: 9` when copying (kill them before re-staging).
- **No assumptions beyond implemented API:** do not invent `lovex.camera`, `lovex.timer`, `lovex.assets`, ECS, or hidden capture functions. Full canonical signatures/types are in `definitions/love.lua`.
