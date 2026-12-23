# LÖVE 12 fork

A fork of [LÖVE][love] 12 on **Lua 5.5** (no LuaJIT) for desktop and the web.

Native `lovex.*` modules add AABB queries/sweeps, input, rich text, sprites/clips/ninepatches,
Tiled maps, GUI/ImGui, render/viewport/post pipelines, debug tools, and small utilities.

- [Engine guide and lovex documentation](DOCS.md)
- [LuaLS definitions](definitions/love.lua)
- [Original LÖVE readme][love-readme]

## Build

```sh
./build.sh desktop   # build web runtime and desktop, stage build/love
./build.sh tests     # run tests
./build/love demos   # run the demos
```

Web builds use [love-web-builder] with the external `megasource-web` dependency
(`MEGASOURCE_WEB`, default `../megasource-web`). Build with
`./build/love --web-build <game> [out]`, or serve locally with `./build/love --web <game>`.

[love]: https://github.com/love2d/love
[love-readme]: https://github.com/love2d/love/blob/main/readme.md
[love-web-builder]: https://github.com/rozenmad/love-web-builder
