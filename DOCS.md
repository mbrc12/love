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

- Option/schema tables are strict and reject unknown fields unless a section notes they are ignored.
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

- Writable fields: `x`, `y`; `z` on Vec3; `z`, `w` on Vec4. Assigning a non-number errors; wrong-width fields error.
- Operators: `+`, `-`, unary `-`, `number * vector` or `vector * number`, `vector / number`, component-wise vector `*`/`/`, `==` (same width and equal components), `tostring` (`VecN(x, y, ...)`). There is no `number / vector`.
- Standard methods: `copy()`, `length()`, `lengthSquared()`, `dot(u)`, `distance(u)`, `distanceSquared(u)`, `normalized()`, `lerp(u, t)`, `unpack()`, `type()`.
- In-place methods (return the same vector): `set(...)`, `add(u)`, `sub(u)`, `scale(s)`, `addScaled(u, s)`, `normalize()`.
- Shared extras (Vec2/Vec3/Vec4): `clampLength(max)` (errors on negative `max`), `project(onto)`, `reflect(normal)`.
- Vec2 extras: `Vec2:cross(u) -> number`, `Vec2:angle()`, `Vec2:angleTo(other)`, `Vec2:perp()`, `rotated(radians)` (returns a new Vec2), `rotate(radians)` (mutates in place and returns self).
- Vec3 extras: `Vec3:cross(u) -> Vec3`. Vec4 has no `cross`, `perp`, angle, or rotation methods.
- Methods are also exposed as static calls on the constructor table: `Vec2.addScaled(v, u, s)`, `Vec2.rotate(v, r)`, useful for hot loops.

### Scalar helpers and angles

- `clamp(v, min, max)`: if bounds are inverted (`min > max`), returns the midpoint `(min + max) / 2`.
- `lerp(a, b, t)`, `inverseLerp(a, b, v)` (`nil` if `a == b`), `smoothstep(a, b, v)` (`a == b` returns 0 below `a`, 1 at/above), `remap(v, inMin, inMax, outMin, outMax)` (`inMin == inMax` returns `outMin`).
- `sign(v)` (`-1`, `0`, `1`), `round(v, places?)` (integer `places`, default 0, rounds via `floor(v * 10^places + 0.5)`), `wrap(v, min, max)` (errors if `max < min`; `max == min` returns `min`), `pingpong(v, length)` (returns 0 when `length <= 0`), `approach(current, target, step)` (errors if `step < 0`).
- `approximately(a, b, epsilon?)` (default `1e-6`, compares `|a - b| <= |epsilon|`).
- `normalizeAngle(radians)` maps to `[-pi, pi)`; `angleDelta(from, to)` shortest signed delta in `[-pi, pi)`; `lerpAngle(a, b, t)` shortest arc; `distance(x1, y1, x2, y2)`.
- `Vec2.fromAngle(angle, radius?)` uses the same angle convention.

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

- `AABB(x?, y?, w?, h?)` (missing values default 0) or `AABB(pos: Vec2, size: Vec2)`. Negative width/height is stored as 0, including on `box.w`/`box.h` writes and `setSize`.
- Fields: writable `x`, `y`, `w`, `h`; unknown fields error. `tostring` formats `AABB(x, y, w, h)`.
- Mutators returning the box: `set(x, y, w, h)`, `setCenter(center: Vec2)`, `setSize(size: Vec2)`, `move(delta: Vec2)`, `includePoint(point: Vec2)`, `merge(other)`. `includePoint` expands to include the point; `merge` unions with the other box.
- Queries: `getCenter() -> Vec2`, `getSize() -> Vec2`, `copy()`, `type() -> "AABB"`.
- Constructor methods are also callable on the constructor table: `lovex.aabb.AABB.move(box, delta)`, etc.
- `fromPoints(a: Vec2, b: Vec2)`, `fromCenter(center: Vec2, size: Vec2)`; negative sizes clamp to 0.

### Pure box functions

- `intersects(a, b, expand?)`: touching edges count; optional finite `expand` grows `a` on every side.
- `containsPoint(box, point)`, `containsBox(box, other)`: edges count as inside.
- `intersection(a, b) -> AABB?`: only positive-area overlaps (touching returns `nil`).
- `union(a, b)`, `closestPoint(box, point)`, `distanceSquared(box, point)`.
- `sweep(moving, stationary, velocity) -> time?, normal?, overlapX?, overlapY?, startedOverlapping?`: earliest closed intersection fraction in `[0, 1]`, or `nil` when none. At `time`, `overlapX`/`overlapY` are non-negative interval intersection lengths (one is 0 at a face or corner; both positive for an initial overlap). `normal` is present only for a unique face contact; it is `nil` for corner contacts and initial overlaps. `startedOverlapping` is true only when both overlaps were positive at time 0; initial touches return `time = 0` with side/foot normal when one overlap is positive and the other zero.
- `raycast(box, origin, direction, maxTime?) -> time?, normal?`: default `maxTime` is 1. `normal` is the entry face normal pointing back toward the ray origin. A ray starting strictly inside the box returns `time = 0` and a zero normal `Vec2(0, 0)`; a zero direction misses unless the origin is strictly inside. A ray starting exactly on an edge and moving inward returns time 0 with the entry face normal.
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

- `newWorld(settings?)`, `newWorld("grid"|"bvh")`, or `newWorld({ mode = "grid"|"bvh", ... })`. A non-table/non-string argument errors; unknown table fields are ignored.
- Grid settings are per-world only: `cellSize = 64`, `largeBodyMinCells = 64`, `longPathMinCells = 256` (positive integers up to 1e9). BVH ignores grid tuning. Default mode is `"grid"`.
- `world:newBody(box, { layer?, mask?, enabled? })`: defaults `layer = 1`, `mask = 0xFFFFFFFF` (all 32 bits), `enabled = true`; unknown option keys are ignored. `layer`/`mask` are integers cast to 32 bits; `enabled` must be boolean.
- **Keep every returned Body referenced from Lua.** Collecting its userdata detaches and removes it from the world.
- Bodies: `isEnabled()`, `setEnabled(bool)`, `getBox()`, `getPosition()`, `getCenter()`, `getSize()`, `setPosition(pos|x,y)`, `setCenter(center|x,y)`, `setBox(box)`, `query(displacement, mask?)`, `destroy()`, `isDestroyed()`. Mutations reindex the broadphase. Destroyed bodies reject methods and field writes except `isDestroyed()`/`destroy()`.
- Fields `body.layer`, `body.mask`, `body.userdata` are read/write (integers and any Lua value or nil for userdata). Disabled bodies are skipped as query targets; disabled moving bodies return no hits.
- `world:query(box, mask?) -> Body[]`: matches enabled bodies with `body.layer & mask ~= 0`; default `mask` is all 32 bits. Result order comes from the broadphase (unspecified).
- `world:raycast(origin, direction, limit?, mask?) -> Body?, Vec2?, number?`: returns nearest hit body, entry face normal, and displacement fraction/time; `limit` defaults to 1.0, `mask` defaults to all 32 bits; returns `nil` when no body matches.
- `body:query(displacement, mask?) -> SweepHit[]`: non-mutating swept query returning **every** body whose closed boxes intersect during displacement, sorted by `(time, internal creation serial)`. Initial touches and overlaps are reported at time 0. Optional `mask` overrides only the moving body's mask; other bodies' masks do not filter queries, only their `layer` does.
- Each `SweepHit` has `body`, `time` (displacement fraction 0..1), `normal?` (nil for corner or started-overlap contacts), `position` (moving body top-left at time), `overlapX`, `overlapY`, projected world-space interval endpoints `overlapMinX`/`overlapMaxX` and `overlapMinY`/`overlapMaxY` (equal contact coordinates when that overlap length is 0), and `startedOverlapping`.
- `lovex.aabb.mergeEarliest(hits, timeDelta?) -> MergedSweepHit?`: optional convenience summary of hits with `time <= minTime + timeDelta` (default `1e-9` in displacement-fraction units; `0` means exact earliest; negative or non-finite `timeDelta` errors). Empty input returns nil. Each hit needs `time`, `position` (Vec2), `overlapX`, `overlapY` (finite non-negative numbers); optional `normal` (Vec2 or nil) and `startedOverlapping` (boolean) are validated. Result fields: `time`, `position` (earliest hit), `commonNormal?` (only when every clustered hit has the same non-nil face normal; nil if any corner/overlap or normals disagree), `overlapX`/`overlapY` (sum of clustered hits' overlap lengths), `startedOverlapping` (any cluster hit), and `hits` (clustered originals). It does not choose physics or move bodies.
- Geometry/query only: `world:move`, slide logic, and `MoveSettings`/`Hit` do not exist. Applications choose movement response from `SweepHit[]`.
- `world:remove(body)`, `world:clear()`, `world:getBodyCount()`: `remove` marks the body destroyed and errors for foreign or already-destroyed bodies; `clear` destroys all bodies.
- `world:debugDraw(transform?, colors?)`: also accepts `debugDraw(colors)` with no transform. Draws broadphase and boxes with rectangles; restores graphics state including color. Colors use positional `{ r, g, b, a? }` tables (`a` defaults 1), keys: `grid`, `enabled` (alias `box`), `disabled`, `large`, `largeDisabled`. Unknown color keys are ignored.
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

Call `input.update(dt?)` once per simulation tick before game logic. `dt` defaults to 0; non-number `dt` raises, while negative or non-finite numeric `dt` is treated as 0. All action lookups search only active contexts, so an action in a popped/disabled/hidden context behaves like an unknown action (`false`, or `nil` for `value`/`status`).

- `input.bind(name, type, bindings[], options?)` adds an action to the implicit default context. Raises on duplicate names, unknown top-level option keys, invalid option values, or malformed bindings.
- `input.held(name)`, `pressed(name)`, `released(name)`, `value(name)` query action state after `input.update`. Unknown/inactive actions return `false` (or `nil` for `value`).
- `value` is `0` for button while up and its strength `0..1` while down (even below the press threshold); axis is signed `-1..1` with deadzone rescaled; vector2 returns a fresh `Vec2` with radial deadzone and diagonal normalization; digital axis contributes `1`.
- `input.claim(name)` **consumes exactly one** buffered press and returns `true` when one was consumed, otherwise `false`; it never raises for unknown/inactive actions or missing buffering.
  - It succeeds only for an active action with `buffer > 0` and at least one recorded press satisfying `pressTime >= now - buffer` (age `<= buffer`; the exact boundary is still valid, where `now` is the last updated input clock). It removes the **oldest valid** entry; expired entries are skipped and pruned on the next `update`.
  - Every press edge while `buffer > 0` appends one timestamp when the update processes that edge. Multiple presses can therefore be queued; each successful `claim` removes one entry, and remaining presses stay queued until claimed or expired.
  - `claim` only removes from the buffer. It does not change `pressed`, `held`, `released`, `value`, interaction `phase`/`progress`, or consume press edges: claiming on the same tick as `pressed` still reports `pressed`/`held`, and a released press can be claimed while still in its window. `status(name).buffered`/`bufferLeft` immediately reflect the next remaining press (or `false`/`0`).
  - Seeded presses are not buffered or claimable: when a context activates while controls are already held, or input resets after ImGui/focus suppression, actions are seeded with edges suppressed and no buffer entry.
- `input.buffered(name)` is a pure predicate that returns `true` iff an active action has at least one recorded press inside its buffer window (`pressTime >= now - buffer`) without consuming anything. It returns `false` for unknown/inactive actions, actions with no `buffer` or `buffer <= 0`, and when all recorded presses have expired or been claimed. It does not change `pressed`, `held`, `released`, `value`, `phase`, or `progress`.
- `input.status(name)` returns `nil` for unknown/inactive actions, otherwise a fresh snapshot with fields listed below. `status.buffered` uses the same test as `input.buffered(name)`; `status.bufferLeft` is `(pressTime + buffer) - now` for the oldest valid buffered press (the next one `claim` would consume), clamped to 0 when none; at exact expiry `buffered` is still `true` and `bufferLeft` is `0`.
- Buffer entries are timestamped with the input clock after adding `dt` during the update that processes the press edge. They expire when `pressTime < now - buffer`; `update` prunes expired entries, and queries/claims apply the same inclusive cutoff.
- A press and release between two updates both produce edges on the next update.
- Window focus loss releases keyboard/mouse/touch controls; gamepad unplug releases that device.
- `input.clear()` resets device/action runtime state (edges, interaction/repeat state, buffered presses, pointer deltas/state) but keeps contexts, bindings, and the stored pointer transform.
- `input.inject(event)` queues synthetic event tables for tests/replays (types: `keydown`, `keyup`, `mousedown`, `mouseup`, `mousemove`, `gamepadpressed`, `gamepadreleased`, `gamepadaxis`, `touchdown`, `touchup`, `touchmove`, `focuslost`). Fields: key events require `scan` or `key` (missing one is derived from the other); mouse events require `button` (name or integer) and use optional `x`/`y`; `mousemove` uses optional `x`/`y`/`dx`/`dy`; gamepad events use `device` (default 0), plus `button` or `axis` and `value` (default 0) for axes; touch events use `id`, `x`, `y`, `dx`, `dy` (default 0). Unknown event types, scancodes, buttons, or axes raise.

### Bindings

- Binding prefixes: `scan:<key>` (physical), `key:<key>` (logical), `mouse:<button>`, `pad:<button-or-axis>`, `stick:left`/`stick:right`, `stick:left:<up|down|left|right>`/`stick:right:<direction>`, `dpad`, or key-vector table.
- Use `scan:` for WASD so layout doesn't move controls. Key names accept SDL names plus common aliases (`enter`/`return`, `esc`/`escape`, `space`, `tab`, `backspace`, arrows, `lshift`/`rshift`, `lctrl`/`rctrl`, `lalt`/`ralt`, `lgui`/`rgui`, single letters/digits).
- `mouse:left`/`l`, `mouse:right`/`r`, `mouse:middle`/`m`, `mouse:x1`/`back`, `mouse:x2`/`forward`, or integer buttons `1..32`.
- `pad:a`, `pad:b`, `pad:x`, `pad:y`, `pad:start`, `pad:back`/`select`, `pad:guide`, `pad:leftshoulder`/`lb`, `pad:rightshoulder`/`rb`, `pad:dpadleft`/`dpleft`, etc.; axes `pad:leftx`, `pad:lefty`, `pad:rightx`, `pad:righty`, `pad:lefttrigger`/`triggerleft`, `pad:righttrigger`/`triggerright`.
- Binding kind must match action type: button accepts scan, key, mouse, pad button/axis, and stick direction; axis accepts scan, key, mouse, pad button/axis; vector2 accepts only `stick:left`/`stick:right`, `dpad`, and key-vector tables. `dpad` cannot appear on button/axis actions, and stick/vector bindings cannot feed button/axis actions.
- Digital directions `stick:left:up`/`:down`/`:left`/`:right` (and right stick) feed button actions and keep analog strength in `value`.
- Key vector table: `{ keys = { up = "...", down = "...", left = "...", right = "..." } }`; directions are parsed as button-style binding strings (scan/key/mouse/pad/stick direction).
- Bindings argument is always an array table, even with one binding; non-table or malformed entries error. Unknown binding prefixes/names error.

### Action options

- `buffer`: seconds a press remains claimable; `0` disables buffering. Negative values are clamped to `0`; non-number values error. Default `0`.
- `threshold` / `releaseThreshold`: analog press/release thresholds with hysteresis. Defaults `threshold = 0.5`, `releaseThreshold = 0.4` (or `threshold * 0.8` when only `threshold` is supplied). Values outside `0..1` error, and `releaseThreshold > threshold` errors.
- `deadzone`: radial for vector actions, scalar for axes (rescaled after deadzone); must be in `[0, 1)`. Default `0.25` for `vector2`, `0` otherwise.
- `hold`: seconds before status phase becomes `"performed"`; non-negative, default `0` (disabled).
- `tap`: maximum seconds for press+release tap; non-negative, default `0` (disabled). A release within `tap` performs; exceeding it while down or after release cancels.
- `multiTap = { count = 2, window = 0.3 }` when present: enables multi-tap counting; `count` must be positive integer and `window` positive finite.
- `["repeat"] = { delay = 0.35, rate = 0.05 }` when present: enables repeat counting; `delay` non-negative finite, `rate` positive finite; reported in `status.repeat`.
- `mods`: required modifier names (string or array), e.g. `{ "ctrl" }`, `"shift"`, `"lalt"`. Recognized modifiers: `shift`, `ctrl`/`control`, `alt`, `gui`/`super`/`meta`, and side-specific `lshift`/`rshift`/`lctrl`/`rctrl`/`lalt`/`ralt`/`lgui`/`rgui`.
- `chord`: another action name in the same context that must be down for this action to activate.
- Actions with explicit `mods` or `chord` are more specific than plain bindings for the same control in the same context: they claim those controls first, suppressing plain siblings when active.
- Unknown top-level option keys error. Nested `multiTap`/`repeat` tables ignore unknown keys.

`status(name)` fields:

- `phase`: interaction phase `"started"|"ongoing"|"performed"|"canceled"` for hold/tap/multiTap actions, or `nil` when no interaction is active.
- `progress`: interaction progress in `0..1`.
- `heldFor`: seconds since the action most recently went down, or `0` while up.
- `repeat`: repeat ticks generated in the latest update.
- `source`: binding source label that produced the current value, or `nil` while up.
- `buffered`: whether any press is inside the buffer window, same as `input.buffered(name)`.
- `bufferLeft`: seconds remaining for the oldest valid buffered press, or `0` when none is buffered.

### Contexts

```lua
local menu = input.context("menu", { priority = 50, exclusive = true })
menu:bind("accept", "button", { "scan:return" }, { buffer = 0.2 })
input.push(menu)
-- ...
input.pop(menu)
```

- Default context is always active at lowest priority unless an exclusive context hides it.
- `input.context(name, options?)` returns/creates the named context and applies `priority` (integer, default `0`), `exclusive` (boolean, default `false`) and `enabled` (boolean, default `true`); non-table options error, unknown option fields are ignored.
- `input.push(context|name)` activates a context and returns it. A string name must resolve to an existing context or errors. Pushing an already-active context removes its old stack position and re-appends it at the top.
- `input.pop(context?)` removes the top context when omitted/nil, or removes the given context handle from wherever it sits on the stack; returns the removed context, or `nil` when the stack is empty or a handle was not on the stack. String names and non-context arguments error.
- Context methods: `bind`, `unbind`, `clear`, `setPriority`, `setExclusive`, `setEnabled`, `getName`. `bind`/`unbind`/`clear`/`setPriority`/`setExclusive`/`setEnabled` return self for chaining; `unbind` ignores unknown names; `getName` returns the name string. Context `bind` validates the same way as `input.bind`.
- `unbind`/`clear` remove bindings; `clear` keeps the context itself and its stack/priority settings. Disabled contexts stay registered on the stack but are skipped by arbitration.
- Higher priority wins; equal priority uses the newest pushed context (topmost stack entry); an exclusive context hides every context after it in arbitration order (all lower-priority contexts and equal-priority contexts pushed earlier), including the default context.
- Activating a context while a key is held seeds state without a press edge; re-pushing does not leak a phantom press. Deactivating a context clears its seeded/runtime state (including buffered presses); reactivating it seeds held controls with edges suppressed.

### Pointer

- `input.pointer()` returns a fresh snapshot `{ x, y, dx, dy, down, pressed, released, source }`.
- `x`/`y` are world-space coordinates after the pointer transform; `dx`/`dy` are per-tick world-space deltas (reset to 0 when the owning source changes or mouse input is suppressed). `down` is true while any touch or the primary mouse button (left) is down; `pressed`/`released` are primary-pointer edges. `source` is `"mouse"` or `"touch"`; any active touch takes precedence over mouse, and transformed synthetic mouse from touch is ignored for duplicate pointer state.
- `input.setPointerTransform(transform?)` sets the screen → world `love.math.Transform` applied during `input.update`; `nil` clears it. Other argument types error. `input.getPointerTransform()` returns a copy of the stored transform, or `nil` when none is stored (an identity transform set explicitly still returns a Transform copy).
- Actions stay in raw device space; only pointer coordinates are transformed. `lovex.render.updatePointerTransform` composes manager and Draw transforms for you.
- ImGui contexts with input enabled automatically suppress game mouse/keyboard/pointer while using them; gamepad is never suppressed; no capture flags are required in game code. While suppressed, pointer position still updates but mouse deltas are 0 and pointer down/pressed/released are false; when claims release, keyboard requires a fresh press and no synthetic press or pointer delta jump is emitted.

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

- `lovex.viewport.new(width, height, settings?)`: `width`/`height` must be positive integers; settings fields are `format` (pixel format name, default `"normal"`), `msaa` (non-negative integer, default 0), and `cameraMode` (`"center"` default or `"topleft"`). Unknown settings fields are ignored; invalid values error. Requires a created `love.graphics` module.
- Viewport: `getWidth()`, `getHeight()`, `setSize(w, h)` (positive integers; recreates canvas; errors while viewport is active; returns viewport), `getCanvas()`, `getCamera()`, `getCameraMode()`, `push()`, `pop()`.
- `push()` saves all graphics state, selects the viewport canvas, and replaces the current transform with the camera matrix; `pop()` restores state. Nested pushes work; `pop()` validates that the same viewport is active, that the graphics stack depth was not changed while active, and errors when no viewport is active. `push()`/`pop()` return no values.
- Camera fields: `x`, `y`, `zoom` (positive finite, default 1), `rotation` (radians, finite); defaults `0, 0, 1, 0`. Assigning non-finite values or non-positive zoom errors.
- Camera methods: `getPosition()`, `setPosition(pos|x,y)`, `getZoom()`, `setZoom`, `getRotation()`, `setRotation`, `setLimits(left, top, right, bottom)`, `clearLimits()`, `getLimits()`, `worldToViewport(x,y) -> Vec2`, `viewportToWorld(x,y) -> Vec2`, `getTransform()`, `getInverseTransform()`, `push()`, `pop()`. Setters return the camera for chaining.
- `getLimits()` returns `nil` when unset, otherwise four numbers `left, top, right, bottom` (not a table).
- `setLimits` requires finite numbers with `left <= right` and `top <= bottom`, and clamps the camera immediately; limits keep the rotated viewport AABB inside world bounds; oversized views center on the limited axis. `clearLimits()` removes them.
- `camera:push()`/`pop()` manage only the graphics transform stack (push a transform state and apply the camera matrix), not canvas selection; they require `love.graphics`. A camera detached from its collected viewport errors on transform/viewport conversions.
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

- `newDraw(layers?)`: when `layers` is supplied it must be a non-empty array table and is validated immediately (`newDraw({})` errors); with no argument, `drawer.layers` starts as an empty table and `updateLayers()` must be called after populating it before `begin`. `drawer.layers` returns the owned Lua layers table; mutating entries or reassigning `drawer.layers` requires `drawer:updateLayers()` before the next `begin`. `updateLayers()` errors while a frame is active and rejects invalid layers.
- `begin(compositeCanvas)`: requires a `love.graphics.Canvas` render target; every layer viewport canvas must have the same width/height as composite; errors if already active or layers need updating.
- `add(layerName, fn)` or `add(layerName, z, fn)`: adds a command to an existing layer; `z` defaults to 0 and must be finite; commands stable-sort by `z`.
- `finish()`: renders layers in declaration order and composites; returns composite. `abort()` discards queued commands and deactivates without rendering. `isActive()` reports frame state.
- `getPointerTransform()`: composite-canvas → world transform (`cameraInverse * placementInverse`) for the `pointer = true` layer, or `nil` if no layer sets pointer.
- Draw **never clears the composite canvas itself**; the caller or `ScreenManager` clears it.
- Layer schemas are strict (unknown fields error); layer fields:
  - `name` (required non-empty unique string), `viewport` (required `lovex.viewport.Viewport`; its canvas is layer target).
  - `placement` (optional `love.math.Transform` with finite 2D affine values from viewport canvas to composite; default identity).
  - `clear` (color table or `false` to preserve canvas; default clears transparent). Color tables accept positional `{ r, g, b, a? }` or named `{ r, g, b, a? }` with finite numbers and alpha default 1.
  - `composite` callback `(layerCanvas, compositeCanvas)`; default draws layer canvas at `(0,0)`. During the callback the placement transform, blend state, white color, and cleared scissor/shader are active; `layerCanvas` is the postprocessed canvas if a chain is set.
  - `pointer = true` on at most one layer; its placement must be an invertible 2D affine transform.
  - `blend = { mode?, alphaMode? }` with strict keys: default `{ "alpha", "premultiplied" }`; unknown modes/fields error; modes requiring premultiplied alpha reject `"alphamultiply"`.
  - `postprocess = lovex.post.Chain`: applied after layer commands, before compositing; retained by reference so later chain mutation works without `updateLayers()`. Its `apply(layerCanvas)` must return a Texture.
- Rendering flow: save graphics state, for each layer `viewport:push()`, clear or preserve canvas, run commands sorted by z (each command starts with camera transform, white color, alpha/premultiplied blend, cleared scissor/shader/depth/stencil/wireframe), `viewport:pop()`, optional postprocess, then composite target with placement/blend/white color. Errors or unbalanced viewport stacks abort, restore graphics/frame state, and propagate.
- Commands are callbacks with no arguments and are run in the active layer canvas; errors inside commands or composite callbacks clean up and propagate.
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

- `newScreenManager(settings)` is strict (unknown settings error; settings table required). `canvas` is a required strict CanvasConfig: `width`, `height` required positive integers; optional `format` (pixel format name), `msaa` (integer `0..64`), `filter` (`"linear"`/`"nearest"`), `wrap` (wrap constant name). `clear` defaults to opaque black and accepts positional `{ r, g, b, a? }` or named `{ r, g, b, a? }` finite color tables. `fit` is a strict table `{ integer? = false }` (boolean) or function `(canvasW, canvasH, windowW, windowH) -> { x, y, scale }` with finite `x`/`y` and positive finite `scale` (returned `width`/`height`, if any, are ignored/recomputed); default is uniform centered fit. Optional `present(canvas, placement, manager)` replaces the default blit; `placement` is `{ x, y, scale, width, height }`. Invalid settings/hooks/placement error.
- Manager owns the main canvas and transition from/to canvases. Screens receive `draw(self, canvas)`; manager never inspects a screen's Draw/layers and works with raw `love.graphics` screens. Screen objects are tables with optional non-nil function hooks.
- Screen hooks: `enter(self)`, `exit(self)`, `suspend(self)`, `resume(self)` (no extra arguments), `update(self, dt)` (top screen only, not during transitions), `draw(self, canvas)`. Non-nil hooks must be functions; unknown screen fields are ignored, while screen option tables are strict (unknown options error). Navigation during a lifecycle/transition hook errors.
- API: `push`, `pop`, `replace`, `switch`, `getCurrent`, `get(index)` (1-based from bottom; non-integer errors; nil out of range), `getSize`, `isEmpty`, `isTransitioning`, `finishTransition`, `getCanvas`, `getPointerTransform`, `update(dt)`, `draw()`. `push`/`replace`/`switch` return the new top screen; `pop` returns the removed screen or `nil` when empty. `finishTransition()` returns `true` when it interrupted an active transition, otherwise `false`.
- Lifecycle: `push` calls old top `suspend` then new `enter`; `pop` calls old top `exit` then new top `resume`; `replace` calls old top `exit` then new top `enter`; `switch` exits all screens in order and enters the new screen. Manager `update(dt)` requires a nonnegative finite number and updates only the top screen normally; `draw()` clears the manager canvas with `clear`, calls top screen `draw(mainCanvas)`, and presents through fit. With an empty stack `draw()` clears the root window and does not present.
- Transitions: pass `{ transition = { duration, draw, start?, update?, finish? } }` in screen options. `duration` must be positive finite, `draw` is required function, `start`/`update`/`finish` are optional functions. Screen option tables are strict (only `transition`). Incoming `enter`/`resume` runs at start; outgoing `suspend`/`exit` are deferred until completion. `transition.start(ctx)` runs at start, `transition.update(dt, ctx)` runs on manager updates during the transition, `transition.finish(ctx)` runs at completion/interruption before deferred screen hooks, and `transition.draw(ctx)` draws into the manager main canvas (already cleared with `clear`) during `manager:draw()`.
- Transition context `ctx` fields: `operation` (`"push"|"pop"|"replace"|"switch"`), `progress` (0..1), `elapsed`, `duration`, `interrupted`, `width`, `height`, `from` and `to` (arrays of screens). In `draw(ctx)`, `ctx:drawFrom()` and `ctx:drawTo()` render and cache the outgoing/target stack-top screen into transition canvases once per transition (calling them repeatedly does not redraw); they return that canvas or `nil` when the corresponding stack is empty, and are valid only inside transition `draw` (otherwise error).
- During transitions screen `update` is not called and the manager exposes `isTransitioning()`; `update(dt)` advances `elapsed` (clamped to `duration`), calls transition `update`, and completes when elapsed reaches duration (completion does not update screens). Navigation (`push`/`pop`/`replace`/`switch`) or `finishTransition()` during an active transition completes it immediately with `interrupted = true` before performing the new operation.
- Errors in screen/transition hooks propagate; lifecycle rollback covers enter/exit failures on immediate operations.

### Pointer composition

- `lovex.render.updatePointerTransform(input, manager?, draw?) -> transform?` composes contributions, calls `input.setPointerTransform(final)` (or nil), and returns the final Transform or `nil` when there is nothing to compose.
- Manager contributes screen/window → manager canvas (fit placement inverse); Draw contributes composite canvas → world (`cameraInverse * placementInverse`). Draw without a `pointer = true` layer contributes nothing.
- Both: `drawMatrix * managerMatrix`; manager only: screen → canvas; draw only: canvas → world; neither: clears the input transform and returns `nil`.
- `input` normally is `lovex.input`; it must be a table with a `setPointerTransform` function. Invalid/unknown `manager` or `draw` arguments error.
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

- `x`/`y` must be finite; `width`/`height` must be positive finite. Settings is a strict table (unknown keys error).
- `insets`: non-negative integer number (all four sides, default 0) or strict table `{ left?, top?, right?, bottom? }` (default 0 each); `left + right` cannot exceed source width and `top + bottom` cannot exceed source height.
- `mode`: `"stretch"` default or `"tile"`; tiling repeats at one source pixel per destination unit and clips partial tiles.
- `source`: optional strict atlas source `{ x?, y?, w?, h? }`; `x`/`y` are non-negative integers default 0, `w`/`h` must be positive integers and default to the remaining texture extent from `x`/`y`; the rectangle must lie inside texture bounds.
- If destination is smaller than inset sums, side/corner slices compress instead of overlapping.
- Draws one quad with a cached shader/mesh; uses current transform/color/scissor/blend and restores all graphics state (including previous shader and on validation/error paths). It temporarily replaces the active shader rather than composing with it. Errors on invalid types/fields/out-of-bounds.
- The module cache retains shader and mesh objects, not a texture reference after drawing.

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

- `newSprite(texture, source?, settings?)`: requires a `love.graphics.Texture` and created graphics module; validates `source` strict `{ x?, y?, w?, h? }` (non-negative integer x/y default 0, positive integer w/h default remaining extent from x/y, rectangle inside texture bounds). Fields `texture`, `source`, `width`, `height`, method `getQuad()`; fields are read-only and `source` returns a fresh detached table copy each read. `getQuad()` returns a cached Quad (recreated if graphics generation changes).
- `sprite:draw(settings?)` merges sparse draw overrides into the copied creation defaults; override tables are read/copied at each draw call, never retained. Draws one textured quad matching `love.graphics.draw` conventions and returns no values.
- `newClip(spec, settings?)`: stateless grid clip. `spec` is strict and fields are:
  - `texture` required; `source` required strict `{ x?, y?, w, h }` with non-negative integer x/y default 0, positive integer w/h required, and the full `nx * ny` frame grid must lie inside texture bounds; `nx`, `ny` positive integers; `seq?` non-empty contiguous 1-based integer array with values in `1..nx*ny`, default row-major `1..nx*ny`; `duration` positive finite seconds per step; `loop?` boolean default false.
- Grid frames are row-major, starting at 1 top-left. `seq` values can repeat/omit for pingpong/hold patterns.
- `clip:draw(t, settings?)`: `t` must be a non-negative finite number; selects step `floor(t / duration)` from `seq`. Non-loop holds the last frame at/after `clip:totalTime()`; loop wraps modulo `clip:totalTime() = #seq * duration` (at exact total time it wraps to seq[1]). Draws with active color/render state and returns no values.
- `SpriteDrawSettings` fields are strict: `x` (default 0), `y` (default 0), `center` (must be `lovex.math.Vec2`, default `Vec2(0.5, 0.5)` relative pivot), `rotation` radians (default 0), `scale` number or Vec2 (default 1), `flipX`/`flipY` booleans (default false). Numeric values must be finite; unknown fields or wrong types error.
- Resolution order: engine defaults → creation table copy → sparse draw table. Creation settings are copied at construction, so later changes to the creation table do not affect the sprite/clip; draw override values are read at each draw call. `center = Vec2(0,0)` is top-left, `Vec2(1,1)` bottom-right; values outside 0..1 allowed.
- Draw transform composes as `active * local` (matching `love.graphics.draw`), with `local` built from position, rotation, scale/flips, and pivot; uses active color/shader/blend/scissor.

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
  - A function `f(text, x, y)` that draws that slice with active graphics state/font/color (usually `lovex.text.style.*` or custom). Direct calls validate that `text` is a string and `x`/`y` are finite numbers; errors from the function propagate.
  - A compatibility table `{ color = ..., ...extra }`; keys must be strings. Only `color` affects drawing; extra keys are deep-copied into the style snapshot (nesting depth capped at 32). `color` defaults to white, components are finite numbers in `0..1`, positional `{ r, g, b, a? }` (first three required, alpha default 1) or named `{ r, g, b, a? }` (r/g/b required, a optional). Table styles are copied into rendered snapshots and drawn through cached `TextBatch`es.
- Style factories:
  - `lovex.text.style.color(color)` — requires a table; validates color as above; returns a closure that draws that slice using the explicit color and active graphics state.
  - `lovex.text.style.wave({ amplitude? = 2, wavelength? = 24, speed? = 1, phase? = 0 })` — vertical sine offsets per shaped glyph center x; uses `love.timer.getTime()` when drawn; preserves shaping/kerning/ligatures/span width. Validation: `amplitude >= 0` finite, `wavelength > 0`, `speed`/`phase` finite (negative speed is allowed), unknown keys error; params may be omitted/nil for defaults but non-table non-nil errors.
  - `lovex.text.style.shake({ amplitude? = 2, speed? = 30, seed? = 0 })` — deterministic per-glyph/tick/seed offsets; preserves shaped geometry. Validation: `amplitude >= 0` finite, `speed >= 0` finite, `seed` finite, unknown keys error. Tick is `floor(time * speed)` wrapped modulo `2^32`; `speed = 0` holds one deterministic offset.
- Style functions shape each span once during draw with active font (or the layout font temporarily set by `RenderedText:draw`) and offset actual glyph vertices; function-style lines are drawn span-by-span, with left/center/right alignment supported but no justify stretching (under `"justify"` they stay left).

### Wrapping and layout

- `lovex.text.render(spans, width, lineGap, font, align?) -> RenderedText` (requires created graphics module).
  - `spans` must be a table; `width` > 0 finite; `lineGap` >= 0 finite; `font` must be `love.graphics.Font`; `align` defaults `"left"` and must be a string.
  - `align`: `"left"`, `"center"`, `"right"`, `"justify"`.
- Spans concatenate into one stream before wrapping; style boundaries never create word breaks.
- Greedy wrapping at spaces; trailing spaces at wrapped line ends are dropped; over-wide words split by Unicode codepoint; explicit `\n` preserves empty lines; a trailing newline creates a final empty line.
- Empty `spans` returns no lines and height 0.
- `justify` distributes extra width across spaces on non-final wrapped lines (not followed by newline); final/newline-terminated lines stay left. Under `justify`, function-style lines stay left-aligned (no stretching); `left`/`center`/`right` still align function-style lines.
- Height: `(lines - 1) * (lineHeight + lineGap) + lineHeight`, or 0 empty.

### `RenderedText`

Fields are read-only (writes error): `lines`, `width` (wrap width), `lineGap`, `align`, `font`, `lineHeight`; methods `height()`, `draw(x, y, mode?)`, `typewriter(charsPerSec)`.

- `lines` returns fresh arrays of `{ y, width, height, spans = { { text, style, y }, ... } }` (named fields, spans array); table style snapshots are deep-copied (including extra keys, depth limit 32); mutating returned tables never changes layout/cache.
- `rendered:draw(x, y, mode?)`:
  - `x`/`y` must be finite numbers; `mode` must be a string; returns no values. Draws cached lines using active transform/color/shader/blend/scissor; does not alter canvas/color/transform.
  - `mode` anchors the rendered layout box (`rendered.width` × `rendered:height()`) at `(x, y)`. Values: `"topleft"` (default when omitted/nil), `"top"`, `"topright"`, `"left"`, `"center"`, `"right"`, `"botleft"`, `"bot"`, `"botright"`; any other string/non-string errors.
  - Function-style draws temporarily set the layout font and restore the previous font; errors clean up state.
- `rendered:typewriter(charsPerSec) -> AnimatedText`:
  - `charsPerSec` must be a non-negative finite number.
  - At `time == 0` the first character is visible; character `n` (1-based Unicode codepoint) appears at `(n - 1) / charsPerSec`.
  - Negative time shows none; time past the final character shows all. `charsPerSec == 0` shows everything immediately for non-negative time.
  - Views keep original wrap width, line positions/widths, alignment, line height and full `height()`; `lines` spans are truncated to visible Unicode codepoints (unseen lines still appear with empty spans). Repeated times with the same visible count return the same cached `RenderedText`; partial-line draw batches are cached.
- `AnimatedText` is callable `animated(time)` or `animated:render(time)`; time must be a finite number (negative allowed) and non-finite/non-number errors. Fields are read-only; writes error.
- `lovex.text.newAnimated(fn)` wraps a custom Lua function `time -> RenderedText`; `fn` must be a function, must return a `RenderedText` (otherwise errors), and callback errors propagate.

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

- `lovex.post.newEffect({ name, shader, params? }) -> Effect` (strict spec table; requires created graphics module):
  - Custom single-pass shader using standard `effect()` entry; `name` non-empty string, `shader` must be a `love.graphics.Shader`; `params` optional table.
  - Param keys must be strings and cannot be `name` or `enabled`; each value is a finite number or an array of 2-4 finite numbers. Each param key must match an active float scalar or vec2/vec3/vec4 uniform with matching component count; unknown/missing uniforms error.
  - Params read/write as `effect.paramName`; reads return a number or fresh array table; writes validate finite values and uniform component count. Invalid/unknown writes error. `effect.enabled` boolean default true; `effect.name` read-only.
- `lovex.post.newChain({ effects?, filter?, format?, clear? }) -> Chain` (strict settings table):
  - `filter`: `"nearest"` default or `"linear"`; `format` default `"normal"` (pixel format name); `clear` positional 3-4 finite color values default `{0,0,0,0}` (alpha defaults 1 if only 3); `effects` optional strict array of Effect objects.
  - Owns lazy cached canvases, saves/restores caller graphics state on success/error, and recreates buffers if graphics/size changes.
- `chain:apply(source, { width?, height? }?) -> Texture`: `source` must be a `love.graphics.Texture`; options are strict with optional positive integer `width`/`height`, both defaulting to source pixel size. Returns lazy-owned output canvas valid until next apply. Enabled effects run in order (disabled effects skipped); source filter used for initial copy; chain filter used for owned canvases. Targets premultiplied RGBA; no gamma/sRGB conversion in chain.
- `chain:add(effect)` appends and retains the Effect (returns no values); `chain:getEffect(name)` returns the first effect with that name or `nil` (name must be string).
- Predefined effects (constructors under `lovex.post.effects`, each returns mutable `Effect`, accepts optional param overrides table, and validates ranges/unknown params):
  - `glow({ minLuma = 0.7, strength = 1 })`: luminance threshold + separable Gaussian blur radius capped at 16 px + additive combine; `minLuma` 0..1, `strength` >= 0 (output pixel sigma).
  - `chromaSep({ angle = 0, radius = 0.3 })`: RGB channel separation; `angle` radians finite, `radius` >= 0 output pixels.
  - `scanlines({ width = 2, phase = 0, thickness = 0.8, opacity = 0.3, color = {0,0,0} })`: `width` > 0 half-period output pixels, `phase` radians finite, `thickness` > 0 exponent, `opacity` 0..1, `color` exactly 3 channels 0..1.
  - `phosphor({ strength = 0.18 })`: three-column RGB phosphor mask; `strength` 0..1.
  - `filmGrain({ strength = 0.08, size = 1, seed = 0 })`: additive hash grain; `strength` >= 0, `size` >= 1 output pixels (finite), `seed` finite; caller advances seed for animation.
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

- `lovex.gui.simple.new(settings?)`: owns context/input/font atlas; strict settings `theme` (`"dark"` default or `"light"`), `font` filesystem path, `fontSize` positive finite default 16, `input` boolean default true. Unknown settings or invalid values/font paths error. Returned object exposes only `form(self, ...)`; update/render are module-level.
- Global lifecycle:
  - `lovex.gui.update(dt?)` in `love.update`: validates dt (default 1/60, positive finite; non-number/non-positive/non-finite errors), errors if any live simple GUI frame is already active, then begins frames/processes input for all live simple GUI instances and clears per-frame form ids.
  - `lovex.gui.render()` in `love.draw` after game content: no-op when no live simple GUI instances exist; otherwise requires an active update frame and ends all active frames, drawing submitted forms to the root canvas with identity screen projection and preserving graphics state.
  - `gui:form(table, settings?) -> values` submits one form; only valid during an active module update/render frame. Duplicate form `id` in the same frame errors; duplicate variable names in a form schema error.
- Form settings are strict: `id` non-empty string default `"default"`, `title` string default `"Simple"`, `x`, `y` finite numbers (default 0), `width`, `height` finite numbers, `collapsed` boolean default false, `open` boolean default true, `values?` table. Position/size/collapsed use ImGui `Cond_Once` semantics; `open` is tracked per form id and user close state persists unless the requested `open` changes. Other keys error.
- `values` overrides stored values for matching control variable names for this call without mutating the supplied table; extra keys are ignored. The returned table is a fresh copy containing only current control variables (mutating it does not change stored state). Stored values persist per form `id` and variable name; hidden variables keep values until they return; changing a variable's control type (or an unusable stored combo value) falls back to that control's default. Non-control rows do not appear in values.
- Row formats:
  - `"text"` string: full-width static text.
  - `{ label, text }`: label + static value (both strings).
  - `{ label, controlSpec, varName }`: label + control, returns value under non-empty unique `varName`; `controlSpec` is either a control name string (for options-free controls) or a table `{ "control", option = value, ... }`; unknown options error.
  - `lovex.gui.simple.separator()`: separator row.
- Controls (all validate types/ranges; defaults shown):
  - `checkbox`: boolean, optional `value=false`.
  - `slider`: number finite, required `min`, `max` with min<max; optional `format` string, `value` number default `min`.
  - `sliderInt`: 32-bit integer, required integer `min`, `max`, min<max; optional `format` string, `value` integer default `min`.
  - `drag`: number finite, required `min`, `max`, `speed > 0`; optional `format` string, `value` number default `min`.
  - `inputInt`: 32-bit integer, optional `step=1`, `fastStep=100`, `value=0` (integers).
  - `inputFloat`: number finite, optional `step=0`, `format="%.3f"`, `value=0`.
  - `inputText`: string, optional `value=""`.
  - `inputTextMultiline`: string, optional `width=0`, `height=0` (finite numbers), `value=""`.
  - `combo`: integer 1-based, required non-empty array of string `items`, optional `height` integer (default -1/auto), `value=1` validated within `1..#items`.
- Schema/values/options validate before drawing; all controls validate supplied values against their value kind and combo range.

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

- `lovex.gui.imgui.new({ font?, fontSize?=16, theme?="dark", input?=true }) -> Context`. Validates font string/path, positive finite fontSize, theme `"dark"`/`"light"`, boolean input; font load errors raise.
- Lifecycle: `beginFrame(dt?=1/60)` requires created graphics, positive finite dt (errors if already active), installs/updates raw SDL input, updates display size, and sets ImGui input claims. Widgets must be called between `beginFrame` and `render`; `render()` ends the frame and draws to the root canvas with identity screen projection, preserving game graphics state and active canvas/transform; errors before `beginFrame`. `isFrameActive()`, `setInputEnabled(bool)` (returns self), `isInputEnabled()`, `getDisplaySize() -> width, height`.
- Screen-space only; ignores active camera/canvas/transform for drawing. Each context owns its own ImGui state/font atlas. No docking, multi-viewports, `imgui.ini` persistence, or user texture widgets.
- Windows/containers: `beginWindow(title, options?) -> visible, open`; always pair with `endWindow`. Options: `x`, `y`, `width`, `height`, `open`, `collapsed`; `always` applies position/size/collapsed every frame (`Cond_Always`) instead of once; boolean flags `autoResize`, `noTitleBar`, `noResize`, `noMove`, `noCollapse`, `noBackground`, `noScrollbar`, `noScrollWithMouse`, `alwaysVerticalScrollbar`, `horizontalScrollbar`. `beginChild(id, width?, height?, options?) -> visible` / `endChild`: width/height finite numbers (0 = auto); options boolean `border`, `frameStyle`, `alwaysUseWindowPadding`, `autoResizeX`, `autoResizeY`, `resizeX`, `resizeY`, `noScrollbar`, `noScrollWithMouse`, `alwaysVerticalScrollbar`, `horizontalScrollbar`. `beginGroup`/`endGroup`; `beginDisabled(bool?=true)`/`endDisabled`.
- Text/layout (no return unless noted): `text(text)`, `textWrapped(text)`, `textColored(color, text)`, `labelText(label, text)`, `bulletText(text)`, `separator()`, `separatorText(text)`, `spacing()`, `newLine()`, `sameLine(offset?, spacing?)`, `dummy(width, height)`, `indent(amount?)`, `unindent(amount?)`, `alignTextToFramePadding()`, `setNextItemWidth(width)`, `pushItemWidth(width)`/`popItemWidth()`, `pushTextWrapPos(pos?)`/`popTextWrapPos()`, `setTooltip(text)`. `pushStyleColor(name, color)` accepts a named ImGui style color (e.g. `text`, `windowBg`, `button`, `frameBg`, `header`, etc.) and a color table; `popStyleColor(count?=1)` requires positive integer count.
- Widgets and returns:
  - `button(label, width?, height?)`, `smallButton(label)`, `invisibleButton(id, width, height)`, `radioButton(label, active)`, `selectable(label, selected?)`, `collapsingHeader(label, { defaultOpen? }?)`, `treeNode(label)`, `beginMenu(label, enabled?)`, `menuItem(label, shortcut?, selected?, enabled?)` return a clicked/visible/active boolean as appropriate; `treePop`, `endMenu`, `endMenuBar`, `endMainMenuBar` return no values; `beginMenuBar()`, `beginMainMenuBar()` return visible boolean.
  - `checkbox(label, value) -> changed, value`; `progressBar(fraction, width?, height?, overlay?)` returns no values.
  - `slider(label, value, min, max, format?) -> changed, value` (min < max); `sliderInt(label, value, min, max, format?) -> changed, value` (32-bit ints, min < max); `drag(label, value, speed, min, max, format?) -> changed, value` (min < max); `inputInt(label, value, step?=1, fastStep?=100) -> changed, value`; `inputFloat(label, value, step?=0, format?) -> changed, value`; `inputText(label, value) -> changed, text`; `inputTextMultiline(label, value, width?, height?, readOnly?) -> changed, text` (readOnly disables edits); `combo(label, current, items, height?) -> changed, index` (`current` and returned index are 1-based; items non-empty string array).
  - `plotLines(label, values, options?)` / `plotHistogram(label, values, options?)`: values non-empty finite number array; options `scaleMin`, `scaleMax`, `width`, `height`, `overlay` string; returns no values.
- `colorEdit(label, color, options?) -> changed, color` shows a color edit swatch + picker popup. Input color accepts named fields `r`/`g`/`b`/`a` or positional 1..4 (missing r/g/b 0, a 1; finite numbers). Options: `alpha` default true, `inputs` default true (`false` hides inline fields), `picker` default true, `width` positive finite. Returns a fresh table with named `r`, `g`, `b`, `a` fields. Color names/fields are 0..1.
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
- `lovex.tiled.load(path)` opens via `love.filesystem`; images decode via `love.image` and upload via `love.graphics` (all required; graphics must exist). Tileset image paths resolve relative to the map file and may not escape the game directory.
- Tileset textures are cached per resolved image path and shared across maps; quads are per-map/per-tileset. Cache entries reload when file size/modtime metadata changes; cache clears if the graphics instance changes or module reloads. `lovex.tiled.clearTextureCache()` forces re-decode for later loads (existing maps keep texture references and continue drawing).
- Map fields: `width`, `height`, `tilewidth`, `tileheight`, `layers` (draw order, groups flattened), `tilesets` (ordered firstgid), `properties` (typed table). Methods: `getLayer(name)` (returns same layer object as list entry; nil if absent), `getLayers()`, `getTilesets()`, `getProperties()`, `getWidth()`, `getHeight()`, `getTileWidth()`, `getTileHeight()`. All returned field/getter arrays and property tables are cached plain Lua tables: repeated reads return the same table and writes to returned tables persist for that map object.
- Layer shared fields: `name`, `type` (`"tilelayer"`/`"objectgroup"`), `class`, `visible`, `opacity` (multiplied through groups), `offsetx`, `offsety` (includes group offsets), `properties`; shared methods `getName()`, `getProperties()`.
- TileLayer adds: `width`, `height` (map dimensions), `data` (cached array of raw global tile IDs with Tiled flip bits in row-major order), methods `getWidth()`, `getHeight()`, `getData()`, `draw()`, `draw(x, y)`, `draw(x, y, scale)`, `draw(transform)`. `draw` honors visible, opacity, offsets, horizontal/vertical flips; hidden layer draws nothing; transform composes with active graphics transform; active color is multiplied by opacity when `< 1` and restored. Draw returns no values.
- ObjectLayer adds `objects` in Tiled order; methods `getObjects()`; object positions are top-left pixels including layer offsets. Object tables are cached; object fields: `id`, `name`, `class`, `x`, `y`, `width`, `height`, `rotation` degrees, `point`, `ellipse`, `gid`, optional `polygon`/`polyline` (`{ x, y }[]` relative points), `text?` (see below), `visible`, `properties`.
- Text object `text` table fields: `text`, `fontfamily`, `pixelsize`, `wrap`, `bold`, `italic`, `underline`, `strikeout`, `kerning`, `halign`, `valign`, optional `color` (Tiled `#RRGGBB` becomes `0xRRGGBBFF`; `#AARRGGBB` is converted to `0xRRGGBBAA`).
- Tileset fields: `name`, `firstgid`, `tilewidth`, `tileheight`, `tilecount` (computed from the embedded image dimensions and the tileset's `margin`/`spacing`), `image` (`love.graphics.Texture`); methods `getName()`, `getFirstGid()`, `getTileWidth()`, `getTileHeight()`, `getTileCount()`, `getImage()`. `margin`/`spacing` are read from the tileset JSON but are not exposed as fields.
- Groups are flattened into `map.layers` in draw order with inherited offset, multiplied opacity and combined visibility.
- Custom properties keep their Tiled JSON type (boolean/number/integer/string); properties without a `value` are skipped.
- Refused maps (load error): malformed JSON/non-object root, non-orthogonal orientation, infinite maps, external/referenced tilesets, non-zero layer `x`/`y`, unsupported layer types, invalid/missing field types, missing or wrong-length tile layer data, diagonal/hexagonal flips, tileset image smaller than one tile, image path escaping the game directory, over-large map/tileset counts.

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

- `lovex.json.encode(value, { pretty? = false, indent? = 2, sortKeys? = true }) -> string`; options table is strict, `pretty`/`sortKeys` must be booleans, `indent` must be integer `0..32` (used when pretty). Defaults compact, indent 2, sorted keys.
- `lovex.json.decode(text) -> value`; `lovex.json.read(path)`; `lovex.json.write(path, value, options?) -> true` (uses the same encode options; writes exact encoded bytes through `love.filesystem`). Missing files/invalid paths raise.
- Mapping:
  - `nil` at top level encodes `null`; table array entries cannot be nil holes (`lovex.json.null` is used for JSON null). `lovex.json.array(t?)` / `lovex.json.object(t?)` mark the given table (or a new table) in a weak registry and return that same table.
  - `lovex.json.null` is a singleton sentinel; decoding JSON `null` returns it; `tostring` is `"null"`; identity equality.
  - Booleans, strings (valid UTF-8, JSON escaped; invalid UTF-8 errors), numbers; integers stay integers when representable as int64, floats preserve decimal/exponent form (`1.0` encodes `1.0`; integers outside int64 range decode as floats).
  - Tables with contiguous integer keys `1..n` encode arrays; string-keyed tables encode objects; empty tables default to objects unless marked with `array`; decoded empty arrays/objects retain markers for round-trips. Non-integer numeric keys/bad keys, mixed array/object keys, and sparse arrays error.
- `sortKeys` defaults true for deterministic byte order; object key order is otherwise iteration order.
- Errors: non-finite numbers, cycles, invalid UTF-8 keys/strings, mixed/sparse keys, tables with holes, unsupported Lua types; parse errors include line/column; nesting depth limit is 512 (encode and decode).

---

## 15. `lovex.array`

Typed native contiguous arrays with strict 1-based indexing.

```lua
local a = lovex.array.newIntArray(4, 0) -- [0,0,0,0]
a[1] = 5
local b = lovex.array.newFloat64Array({ 1.5, 2.5 })
local points = lovex.array.newVec2Array(100, lovex.math.Vec2(0, 0))
```

- Constructors: `newIntArray` (int32), `newInt64Array` (int64), `newFloat64Array` (double), `newBoolArray` (bit-packed), `newVec2Array`, `newVec3Array`, `newVec4Array`.
- Each accepts `(count?, fill?)` with count integer >= 0 (negative errors), or a contiguous Lua sequence table to copy (holes, extra keys, or non-sequence tables error). Fill defaults to zero/false. Vector fill values must be the matching `VecN`; vector reads return fresh `VecN` snapshots and writes copy components.
- `#array` and `array[i]` use 1..#array; indices must be integers in range (writes do not grow the array; out-of-range/non-integer errors). Unknown method/field names return nil; assigning unknown fields errors.
- Methods (return self where noted): `getLength()`, `resize(count, fill?) -> self` (preserves existing elements, defaults new fill to zero/false), `fill(value) -> self`, `clear() -> self`, `copy() -> array`, `toTable() -> table` (1-based sequence; vector entries are Vec userdata). `tostring` reports `TypeArray(length)`.
- Value validation: Int32 rejects non-integers/out-of-range, Int64 rejects non-integers, Float64 accepts any Lua number (including non-finite), bool arrays require strict booleans; vector arrays require matching `VecN` width and reject tables/other widths.

---

## 16. `lovex.random`

Deterministic generators; same flavor/seed give identical sequences on desktop and web.

```lua
local rng = lovex.random.RNG("default", 12345)
local roll = rng:integer(1, 6)
local card, index = rng:choice(deck)
local shuffled = rng:shuffled(deck)
```

- `lovex.random.RNG(flavor, seed?)`; canonical flavors (aliases in parentheses):
  - `"fast"` (`"xoshiro128"`) — Xoshiro128** (32-bit values, high-volume cosmetic sampling).
  - `"default"` (`"xoshiro256"`) — Xoshiro256** (64-bit integers, general gameplay).
  - `"secure"` (`"chacha20"`) — ChaCha20 (cryptographic, deterministic stream).
- `seed?` must be an integer; omitting/nil uses OS entropy plus clock/performance counter (intentionally not reproducible). `rng:seed(seed)` resets stream and returns self; `rng:flavor()` returns canonical name (`"fast"`, `"default"`, or `"secure"`). Unknown flavors error.
- Methods:
  - `random()` in `[0, 1)` from 53 explicit bits; `random(min, max)` float in `[min, max)` (returns `min` if equal; errors if `min > max`); `integer(min, max)` inclusive unbiased via rejection sampling (errors if `min > max`); `bool(chance=0.5)` (chance must be in `0..1`; `<=0` false, `>=1` true); `sign()` always `-1` or `1`; `direction()` unit `Vec2` via rejection sampling in the unit disk.
  - `choice(array) -> value, index` returns both values (empty returns `nil, nil`); index is 1-based. `choice(array, probs) -> value, index` uses relative weights: `probs` must have the same array length as `array`, all finite non-negative, with at least one positive weight (need not sum to 1); errors otherwise.
  - `shuffle(array)` in-place Fisher-Yates on the array part `1..#array` and returns array; `shuffled(array)` copies the array part and returns a new shuffled table without mutating input.
- Integers are unbiased; floats never use a C++ distribution.

---

## 17. `lovex.util`

Pure tables/strings, placement, colors, and state machines.

### Tables and strings

- Shallow: `copy(t)` returns a new table; `merge(target, source)` writes all source keys into target and returns target; `defaults(target, source)` fills only missing (nil) keys and returns target.
- `keys(t)`, `values(t)` return fresh arrays of keys/values in unspecified iteration order; `size(t)` counts all keys. `contains(array, value)`, `index_of(array, value) -> index?` (nil if absent), `remove_value(array, value) -> boolean` (removes first equal match, shifts later array elements down, clears last slot), `append_all(target, source) -> target` all operate on the array part `1..#array` only. `contains`/`index_of`/`remove_value` compare with Lua equality.
- Strings: `split(s, separator)` literal separator (non-empty; preserves empty fields and trailing empty field), `join(array, separator)` joins array part with `tostring` (empty separator allowed), `trim(s)` trims ASCII whitespace, `starts_with`, `ends_with`.

### Screen placement

- `fit(contentW, contentH, containerW, containerH, { integer? = false }) -> Fit` with `x`, `y`, `scale`, `width`, `height` (uniform centered fit; integer floors scale with minimum 1). All four dimensions must be positive finite numbers; unknown option fields ignored; options must be table if present.
- `screenToCanvas(x, y, fit) -> Vec2` and `canvasToScreen(x, y, fit) -> Vec2` require finite `fit.x`/`fit.y` and positive finite `fit.scale`; `screenToCanvasTransform(fit) -> love.math.Transform` performs the same screen→canvas mapping and validates those fit fields.

### Colors

- `hexToColor(hex) -> color`: parses 3, 4, 6, or 8 hex digits case-insensitively with optional leading `#`; returns a positional-only array table with `[1]=r,[2]=g,[3]=b,[4]=a` in `0..1` (no named fields; alpha defaults 1 for 3/6-digit forms). Non-string, wrong length, or invalid digits error.
- `colorToHex(color) -> string`: reads positional components `[1]=r,[2]=g,[3]=b,[4]=a` (named keys are not read; missing r/g/b default 0, missing a defaults 1; components must be finite), clamps each to `0..1`, and rounds to bytes. Returns lowercase `#rrggbb`, or `#rrggbbaa` when the rounded alpha byte is less than 255.
- `srgbToLinear(valueOrTable)` and `linearToSrgb(valueOrTable)`: accept a finite channel number or a positional color table `[1..4]` (r/g/b required finite, a optional/default 1); tables return a fresh positional array table `[1..4]` with alpha unchanged; non-finite/non-number/invalid table values error.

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

- `StateMachine.new(definition, ...)` validates and stores `states`, sets `initial`, and calls the initial state's optional `enter(self, machine, ...)` (extra args forwarded); if initial `enter` fails, construction fails.
- Definition: `initial` string naming an existing state; `historySize` positive integer default 4; `states` non-empty table keyed by strings whose values are state tables. Unknown definition fields are ignored. States have optional `enter(self, machine, ...)`, `update(self, machine, dt, ...)`, `exit(self, machine)` hooks; any non-nil hook must be a function (including via metatable), otherwise construction errors.
- `switch(name, ...)`: `name` must be a string naming a state; exits old, pushes old name into history (bounded newest-first), changes current, enters new with extra args; returns self. Switching to the current state re-enters it and records the old name. A failing `exit` leaves current/history unchanged and does not call new `enter`; a failing `enter` leaves the target selected and history updated. `switch` inside `enter`/`exit` errors; `switch` inside `update` is allowed and takes effect immediately. Hook errors propagate (with traceback).
- `update(dt, ...)`: validates `dt` is a finite number (non-number/non-finite errors; negative values are not rejected), errors if called while entering/exiting, and calls current state's `update(self, machine, dt, ...)`. Returns no values.
- `getCurrent() -> name`; `getHistory()` returns a fresh copy of previous names newest-first (bounded by `historySize`); `getRecent(distance?)` takes a nonnegative integer distance (default 0 = immediately previous state; non-integer/negative errors) and returns nil when out of range.

---

## 18. `lovex.tween`

Pure easing functions `(t) -> number` for progress in `[0, 1]`; input is not clamped and must be a finite number (non-number or non-finite errors).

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

- `pretty(value, options?) -> string`: nested tables with cycle detection (`<cycle>`), sorted keys, string quoting. Options table is strict: `depth` default 3 (integer `0..512`), `maxItems` positive integer default 64 (max 100000), `maxString` positive integer default 256 (max 10000000), `sorted` boolean default true, `compact` boolean default false. Non-finite numbers print `inf`/`nan`; options wrong type/unknown fields error.
- `pp(value)`: logs the default `pretty` string at `"info"` level (returns no values).
- `log(level, ...)`, `trace(...)`, `info(...)`, `warn(...)`, `error(...)`: `log` requires a level string (`"trace"`, `"info"`, `"warn"`, `"error"`, `"off"`; `"off"` is a no-op); shorthand functions log at their level. `error(...)` logs at error level with stack, optionally enters REPL when `breakOnError`, then raises the formatted message (no args uses `"error"`; multiple args are tab-separated).
- `assert(condition, message?, ...)`: when truthy, returns all arguments unchanged; when falsy, logs at error level with stack (data is message or array of extra args), optionally enters REPL when `breakOnAssert`, then raises the formatted message (`"assertion failed!"` with no message).
- `call(fn, ...)`: requires function; on success returns `true` followed by all function results; on failure logs at error level with stack, optionally enters REPL when `breakOnError`, and returns `false, errorMessage`.
- Levels: `"trace"`, `"info"`, `"warn"`, `"error"`, plus `"off"` filter; default `"trace"`. `setLevel(level)` validates string, `getLevel()` returns current name, `setSink(fn?)` accepts function or nil (nil restores default print sink; errors in sink are reported to stderr).
- `traceback(level?)`: stack traceback string; `level` integer >= 0 default 1.
- Log ring stores entries `{ id, time, frame, level, message, data?, stack? }`; primitive args tab-separated, tables pretty-printed, structured data copied. Log and trace rings each keep the latest 1000 entries.

### Clock, traces, spans

- `debug.update(dt?)` is the single integration tick: validates `dt` finite and `>= 0` (default 0; non-number/negative/non-finite errors), advances clock and frame counter, handles auto-sampling for active captures, and pumps debug servers. Call once per frame if using debug server/capture/UI.
- `getTime()`, `getFrame()` return current debug clock seconds and frame counter.
- `beginSpan(name, { category?, fields? }?)`, `span(name, optionsOrFn, fn?, ...)`, `event(name, { category?, fields? }?)`: trace option tables are strict with `category` string and `fields` table; names must be non-empty strings. `span` accepts either `span(name, fn, ...)` or `span(name, options, fn, ...)`, returns all results from `fn`, marks the span errored on throw and rethrows. Trace entries have `{ id, kind = "span"|"event", name, category?, time, frame, finished, duration?, fields?, error? }`, ring size 1000.
- Span methods: `finish(fields?)` (optional fields table; calling on an already finished span errors), `getElapsed()` (seconds; current duration while open), `isFinished()`.

### Providers and questions

- `provide(name, fn, { description?, group? }?)`: registers a state provider callback (name non-empty string, fn function, options strict with string description/group); duplicate names error; `unprovide(name)` removes it and errors if unknown. Provider return values are serialized; provider failures are recorded per-provider in capture samples/server responses.
- `question(name, fn, { description?, args? }?)`: registers a live question callback (name non-empty string, fn function, options strict with string description/args); duplicate names error; `unquestion(name)` removes it and errors if unknown. `ask(name, args?)` invokes the callback directly and returns all its results; unknown names and callback errors raise.
- Providers/questions execute on the main thread; inspect via UI/server.

### Captures

- `startCapture(options?) -> Capture`: starts the active capture (one at a time; errors if active) and takes an initial snapshot labeled `"start"`. Options are strict: `name?` non-empty string (default `"capture <id>"`), `providers?` (`"all"` or string array; default current providers; explicit array entries must be registered), `autoSample?` boolean default false, `sampleEvery?` integer >= 1 default 1 (frame interval), `maxSamples?` integer >= 1 default 256, `includeLogs?` boolean default true, `includeTraces?` boolean default true. Unknown fields or invalid values error.
- Capture methods: `snapshot(label?) -> index` (label must be string if given; 1-based index; errors at maxSamples), `finish(reason?) -> Capture` (reason string optional; adds final snapshot labeled `"end"` if below maxSamples; errors if inactive; returns self), `isActive()`, `getId()`, `getSummary()`, `getSample(index)` (1-based; out-of-range/invalid errors), `getData()`. Auto-sampling adds unlabeled samples every `sampleEvery` updates while active and below maxSamples; after maxSamples, further snapshots error and auto samples skip.
- `endCapture(capture?)`: finishes and returns the active capture (or a supplied active Capture handle; errors if none/no active/mismatched inactive). `isCapturing()`, `getActiveCapture()` (nil if none), `getCapture(id)` (nil if missing; positive integer), `listCaptures()` (array of summaries, finished then active), `removeCapture(id)` (returns boolean; active removal errors).
- Snapshot values store provider outputs and per-provider errors; logs/traces captured according to options (capture log/trace caps 4096 each). Finished captures kept in bounded history of 16 (oldest dropped).
- Summary fields: `id`, `name`, `reason?`, `startedAt`, `endedAt?`, `duration?`, `frameStart`, `frameEnd?`, `sampleCount`, `providers` array, `logCount`, `traceCount`, `active`. Sample fields: `index`, `label?`, `time`, `frame`, `values`, `errors?`. `getData()` returns `{ id, name, reason?, startedAt, endedAt?, duration?, frameStart, frameEnd?, active, providers, samples, logs, traces }`.

### REPL and breakpoints

- Desktop terminal REPL enables via `lovex.debug.REPL.enable(settings?)`: settings strict with optional `input` function, `output` function, `color` (`"auto"` default, `"always"`, `"never"`), `breakOnAssert` boolean default true, `breakOnError` boolean default true; invalid types/fields error. `disable()` (returns no values), `isEnabled()`, `enter(level?)`: level positive integer default 1; errors invalid level; no-op when disabled or already active.
- `lovex.debug.breakpoint(label?, condition?)`: `label` string optional, `condition` boolean optional; false condition is a no-op. Otherwise records a debug trace event (name `"breakpoint"`, fields `label` (or null), `source`, `line`) plus an info log, and pauses at the caller when REPL is enabled and can block (scripted input callbacks count as blockable).
- `setBreakOnAssert(bool)`, `setBreakOnError(bool)`: require booleans and control REPL breaks on `debug.assert`/`debug.error` and `debug.call` failure.
- REPL supports stepping (`s`, `n`, `f`), frame/local inspection, expression/statement evaluation, continue (`c`), quit (`q`) / EOF exits via normal `love.event.quit`; shows frame and command help; preserves game debug hooks. Web/headless automatic breaks do not block unless a scripted input callback is supplied.

### Debug UI

- `lovex.debug.UI` is disabled by default; `isEnabled()`/`isVisible()` false. `lovex.debug.UI.enable(settings?)` settings are strict top-level `imgui`, `font`, `fontSize`, `theme`, `input`, `window`:
  - `imgui`: optional existing `lovex.gui.imgui.Context` to attach; when supplied, owned context settings are not used and the panel must be drawn inside that context's active frame via `UI.draw()`. Otherwise an owned context is created from `font` (path), `fontSize` (positive finite), `theme` (`"dark"`/`"light"`), `input` (boolean) and driven by `UI.beginFrame(dt?)`/`UI.render()`.
  - `window`: strict table `{ title?, x?, y?, width?, height?, open?, collapsed? }`; defaults title `"Debug"`, width 520, height 420, open true, collapsed false. x/y finite, width/height positive finite, open/collapsed booleans.
  - Enabling sets visible true. `disable()` tears down state; `setVisible(bool)` requires enabled and turning visible resets window-open state; `isVisible()`; `toggle()` no-op when disabled.
  - `UI.draw()` requires attached mode and an active ImGui frame (errors in owned mode/without frame). `UI.beginFrame(dt?=1/60)` requires owned mode, positive finite dt, not already active, and draws the panel; `UI.render()` requires owned mode and active `beginFrame`. Attached/owned misuse errors.
- Panels inspect logs, spans/events, providers, questions, captures/diffs, and server status.

### HTTP inspection server

- `lovex.debug.startServer(settings?) -> Server`; desktop only (web raises clear error). Non-blocking, pumped by `debug.update(dt)`.
- Settings are strict: defaults `host = "127.0.0.1"`, `port = 0` (auto-assigned; integer `0..65535`), `maxClients = 8` (integer `1..64`), `maxBodyBytes = 1048576` (integer `1..100000000`), `quiet = false` (boolean), `allowRemote = false` (boolean). Accepted hosts are exactly `"127.0.0.1"`, `"localhost"` (binds loopback), or `"0.0.0.0"`; `"0.0.0.0"` requires `allowRemote = true`; any other host errors. Unknown fields/invalid values error.
- Security validation: Host header must be loopback (`127.0.0.1`/`localhost`/`::1`) unless bound to `0.0.0.0`; POST requires `Content-Type: application/json`; cross-origin requests rejected; no wildcard CORS; no arbitrary Lua eval endpoint.
- `server:getURL()` (e.g. `http://127.0.0.1:<port>/`, with `0.0.0.0` reported as `127.0.0.1`), `getPort()`, `isRunning()`, `stop()`.
- Endpoints (JSON):
  - `GET /api`: name/version/endpoint list; `GET /api/status`.
  - `GET /api/providers`, `GET /api/questions`.
  - `GET /api/state?provider=&path=`.
  - `POST /api/ask { question, args? }` (missing/unknown → 400/404).
  - `GET/POST /api/captures` (POST returns 201 summary), `GET/DELETE /api/captures/:id` (delete active → 409), `GET /api/captures/:id/samples/:index?path=` (index integer or `"latest"`), `POST /api/captures/:id/snapshots` with `{ label? }`, `GET /api/captures/:id/diff?from=&to=&path=`, `POST /api/captures/:id/stop` with `{ reason? }`.
  - `GET /api/logs`, `GET /api/traces` with query filters: logs support `level` (`trace`/`info`/`warn`/`error`/`off`), `afterId`, `limit` (1–1000 default 100), `capture`; traces support `category`, `afterId`, `limit`, `capture`. Responses include `nextId`.
- Errors are JSON/text with status codes (400/403/404/405/409); request bodies bounded; server shutdown changes don't crash active requests.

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
function play:enter()
    if not self.drawer then
        self.worldViewport = self.worldViewport or lovex.viewport.new(320, 180)
        self.uiViewport = self.uiViewport or lovex.viewport.new(320, 180)
        self.drawer = lovex.render.newDraw({
            { name = "world", viewport = self.worldViewport },
            { name = "ui", viewport = self.uiViewport },
        })
    end
end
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
- Every Draw layer must name a declared, validated layer (`newDraw(layers)` or `updateLayers()` after changing `drawer.layers`).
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

- Ignore corner hits (`hit.normal == nil`) for tangential sliding across adjacent floor tiles; use `overlapX`/`overlapY`, `overlapMinX/MaxX/MinY/MaxY`, and `startedOverlapping` to detect penetration and resolve initial overlaps.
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

---

## 22. `love3d` core prototype

Native 3D foundation loaded alongside `lovex`. It is separate from the 2D `love.*` APIs and does not change `love.graphics` defaults. Coordinates are right-handed, Y-up, with camera forward along -Z. `love3d.math.Vec3` and `Vec4` are aliases of the same native types as `lovex.math.Vec3` and `Vec4`.

### Modules

- `love3d.math`
  - `Mat4` values are immutable 4x4 float matrices; operations return new matrices.
  - Constructors: `identity()`, `translation(v|x,y,z)`, `scale(s|x,y,z)`, `rotationX/Y/Z(angle)`, `axisAngle(axis, angle)`, `perspective(fov, aspect, near, far)`, `orthographic(left, right, bottom, top, near, far)`, `lookAt(eye, target, up)`.
  - Same constructors exist under `love3d.math.Mat4.*` and as module-level shortcuts.
  - Methods/operators: `:clone()`, `:inverse()`, `:transformPoint(p)`, `:transformDirection(d)`, `:getMatrix()` (16 row-major numbers, matching `love.math.Transform:getMatrix`), `:toTransform()`, `m1 * m2`, `m * vec3`, equality and `tostring`.
  - Vectors accept a `Vec3` or a table of three numbers (array or `x/y/z` fields). All inputs must be finite; invalid projection/orthographic/lookAt parameters raise errors.
- `love3d.camera`
  - `newPerspective(options?)`: `fov` radians default `pi/3`, `aspect` default current graphics pixel aspect, `near=0.1`, `far=1000`, `position=(0,0,3)`, `target=(0,0,0)`, `up=(0,1,0)`. Unknown keys error.
  - `newOrthographic(options?)`: `left=-2`, `right=2`, `bottom=-1.5`, `top=1.5`, `near=0.1`, `far=100`, same default pose. Unknown keys error.
  - Methods: `getView`, `getProjection`, `getViewProjection`, `getPosition`, `getTarget`, `getUp`, `getFov`, `getAspect`, `getNear`, `getFar`, `lookAt(eye, target, up?)`, `setPosition`, `setTarget`, `setPerspective`, `setOrthographic`, `setAspect`, `worldToScreen(point, width?, height?)`, `screenToRay(x, y, width?, height?)`.
  - `lookAt`/`setPosition`/`setTarget` return the camera for chaining. `getFov` errors for orthographic cameras; `setAspect` errors for them.
  - Viewport width/height default to current graphics pixel dimensions and must be supplied together. `worldToScreen` returns pixel x, y, NDC z, or nil when behind the camera. `screenToRay` returns near-plane origin and normalized direction; out-of-viewport or non-invertible input raises errors.
- `love3d.mesh`
  - `new(vertices, indices?)` creates a triangle mesh. Each vertex is a table `{x, y, z, nx?, ny?, nz?, u?, v?}`; normals default `(0,0,1)`, UVs default `(0,0)`. Vertex color is white.
  - `indices` is an optional 1-based triangle index array; omitted indices use vertex order and require a multiple of 3 vertices. Non-empty multiples of 3 only; indices must be in `1..#vertices`. All components must be finite.
  - `newBox(width?, height?, depth?)` creates a centered outward-facing box with 24 vertices, 36 indices, normals and UVs; dimensions default 1 and must be positive finite.
  - Methods: `getVertexCount`, `getIndexCount`, `getBounds()` returning `minX, minY, minZ, maxX, maxY, maxZ`. GPU mesh resources are built lazily for the current graphics generation.
- `love3d.render`
  - `draw(mesh, camera, options?)` draws the mesh through the camera.
  - Options: `transform` (`Mat4`, default identity), `texture` (`love.graphics.Texture`, default white), `color` (RGB or RGBA table in 0..1, default white), `shader` (`love.graphics.Shader`, default built-in standard lit shader), `lit` (boolean default true), `lightDirection` (non-zero vector toward the light, default `(0.5, 0.8, 0.6)` normalized), `ambient` (0..1 default 0.25), `depthWrite` (default true), `cullMode` (`"none"`, `"back"` default, `"front"`). Unknown keys error.
  - Built-in standard shader samples `MainTex`, multiplies vertex/draw color, transforms vertex normals by the model matrix and applies Lambert lighting with the ambient term. `lit=false` outputs texture times color.
  - Each call saves and restores all graphics state, clears scissor/stencil/wireframe, uses `lequal` depth testing, CCW winding, back-face culling (unless overridden), alpha-multiplied blending, and `color` as the constant draw tint.
  - Drawing with `depthWrite=true` requires a depth-enabled target: set `t.window.depth=true` for direct screen rendering or activate a canvas with `love.graphics.setCanvas({ canvas, depth = true })`. Missing depth raises an error; state is still restored.
  - The call does not clear the target. Clear color/depth yourself (`love.graphics.clear` also clears attached depth because `cleardepth` defaults to 1).

### Minimal scene

```lua
local Vec3 = love3d.math.Vec3
local Mat4 = love3d.math.Mat4

local mesh = love3d.mesh.newBox(1.2, 1.2, 1.2)
local camera = love3d.camera.newPerspective({
    position = Vec3(0, 0.8, 3.2),
    target = Vec3(0, 0, 0),
    fov = math.pi / 3,
    aspect = love.graphics.getPixelWidth() / love.graphics.getPixelHeight(),
})

local target = love.graphics.newCanvas(320, 180, { readable = true })

function love.draw()
    love.graphics.push("all")
    love.graphics.setCanvas({ target, depth = true })
    love.graphics.clear(0.05, 0.07, 0.09, 1)
    love3d.render.draw(mesh, camera, {
        texture = myTexture,
        transform = Mat4.rotationY(love.timer.getTime()),
        ambient = 0.28,
    })
    love.graphics.setCanvas()
    love.graphics.pop()
    love.graphics.setColor(1, 1, 1, 1)
    love.graphics.draw(target, 0, 0)
end
```

- The prototype deliberately uses an explicit `push("all")`/`pop()` around the offscreen pass, and `love3d.render.draw` itself is fully state-scoped so it can be called inside existing `lovex.render.Draw` callbacks or custom passes.
- `love3d.render.draw` does not set or clear scissor/viewport beyond resetting scissor to none; use the active graphics viewport/canvas.
- The existing 2D `Texture`, `SpriteBatch`, `TextBatch`, `ParticleSystem`, shapes and fonts remain 2D APIs; draw them in a separate 2D pass or overlay after the 3D pass.
- Web uses the same modules and GLSL ES 3 shader path as desktop. The prototype demo is `demos/love3d/`; tests are `tests/love3d-core/` and `./build.sh smoke love3d`.

---

## 23. Pitfalls and conventions checklist

- **Fonts and text:** render text with a captured `love.graphics.Font`; `RenderedText` draws with that font and does not rely on active `getFont()`. Table style colors are multiplied by active graphics color; `style.color` uses active graphics state. Function-style text uses active transform/shader/color and temporarily sets layout font. Extra keys on table styles are snapshot metadata only; only `color` affects drawing.
- **Text spans:** use `{ "text", style? }` lists; `{ text = ..., style = ... }` errors. Typewriter times are finite and negative times show none; `charsPerSec == 0` shows all for non-negative time.
- **Draw:** supply non-empty layers; call `begin` with a composite canvas; call `finish` or `abort`; clear composite yourself or via ScreenManager. `clear=false` preserves layer canvas contents. `updateLayers()` after changing `layers` or layer entries; `newDraw()` with no layers stays unvalidated until `updateLayers()`.
- **Viewport stack:** every `viewport:push()` needs matching `pop()`; errors can abort Draw frames and restore state. `camera:getLimits()` returns four numbers, not a table.
- **Pointer:** update input once per tick; compose pointer transforms via `lovex.render.updatePointerTransform`; don't update during ScreenManager transitions.
- **AABB bodies:** keep Lua references; GC removes detached bodies. Sweeps report closed intersections, including initial touches; corner contacts and started overlaps have no unique normal. Pure `aabb.raycast` returns time 0 and zero normal when starting strictly inside; world raycasts default `limit` and `mask` to 1.0/all bits. Queries test the moving mask against other bodies' layers only; `intersection` excludes zero-area touches.
- **Input:** bind physical keys with `scan:`; options validate (e.g. `releaseThreshold <= threshold`); use `["repeat"]` table key; call `input.update(dt)`. `claim` consumes one buffered press without changing edges (`pressed`/`held` stay true) and returns false for unknown/inactive/unbuffered actions; `buffered`/`status.buffered` only test the inclusive `age <= buffer` window.
- **Post:** shader-agnostic; use premultiplied alpha; parameters validated; glow radius caps at 16 px; `Chain` output owned until next `apply`; `newEffect` params must match active uniform names and component counts.
- **ImGui:** beginFrame/render pairing; widgets only inside frames; screen-space root canvas; no docking/ini/viewports; simple forms require global update/render order; `setInputEnabled` false clears claims.
- **Debug:** call `debug.update(dt)` for server/capture auto behavior (`dt` finite nonnegative); server loopback-only unless host `0.0.0.0` with `allowRemote=true`; no arbitrary Lua eval endpoint; REPL desktop-terminal-only automatically; UI disabled by default and attached/owned modes are mutually exclusive.
- **Tiled:** map/layer/tileset/property tables are cached; modifying them persists. Tileset image paths are resolved relative to the map and cannot escape the game directory; custom property values keep JSON types.
- **Web:** no threads/FFI/LuaJIT; GLSL ES 3; package folder to include assets; standalone `.lua` warns about missing siblings; local `love --web` serves until Ctrl-C; test fullscreen in a normal browser session.
- **Build:** after editing `love/src` or widgets, rebuild with `./build.sh desktop`; after moving/adding test directories rerun CMake/configure via build script; stale `build/love` processes can cause `Killed: 9` when copying (kill them before re-staging).
- **love3d core:** coordinates are right-handed Y-up with forward -Z; `Mat4` values are immutable and use column vectors (`M * v`); `getMatrix()` returns row-major numbers like `love.math.Transform`. `render.draw` requires a depth-enabled target, clears neither color nor depth, and restores all graphics state even on errors. `love3d.mesh` vertex input is `x,y,z,nx,ny,nz,u,v` with normals/UVs optional; triangle indices are 1-based. `Vec3` is the same type as `lovex.math.Vec3`.
- **No assumptions beyond implemented API:** do not invent `lovex.camera`, `lovex.timer`, `lovex.assets`, ECS, or hidden capture functions, and do not assume 3D loaders/collision/animations exist yet. Full canonical signatures/types are in `definitions/love.lua`.
