#!/usr/bin/env bash
# LÖVE 12 workspace: build the engine, run games, package them for the browser.
#
#   ./build.sh                     build the desktop engine, stage it into build/
#   ./build.sh desktop             same
#   ./build.sh run [game]          run a game folder (default ./demos)
#   ./build.sh web <game> [out]    package a game as an HTML5 page
#   ./build.sh tests [desktop|tiled|aabb|viewport|input|util|array|json|gui|imgui|render|tween|post|debug|graphics|sprite|anim|text|web|both]   run tests
#
# Artifacts, all of them in ./build/:
#   build/love            the engine, runs against this machine's Homebrew libraries
#
# The engine is built against Lua 5.5 with no LuaJIT, on desktop and on the web.
#
# The CMake build trees are love/build-macos/ and build-web-emscripten/. The desktop
# executable embeds the web runtime, template and packager.
#
# Dependencies, via Homebrew:
#   brew install sdl3 freetype harfbuzz lua@5.5 openal-soft libmodplug theora libvorbis libogg
set -euo pipefail

root="$(cd "$(dirname "$0")" && pwd)"
src="$root"
tree="$src/build-macos"
stage="$root/build"
webtree="$root/build-web-emscripten"
megasource="${MEGASOURCE_WEB:-$root/../megasource-web}"

usage() {
    sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'
}

# --- build the desktop engine -------------------------------------------------------------
#
# Three flags are load-bearing:
#   -DOPENAL_INCLUDE_DIR / -DOPENAL_LIBRARY  openal-soft is keg-only; without these CMake picks
#       Apple's old OpenAL.framework and the build dies on a missing alext.h.
#   -DCMAKE_PROJECT_INCLUDE=cmake/apple-arc.cmake  compiles Objective-C with ARC, as LÖVE's Xcode
#       project does. Without ARC the Metal renderer aborts on exit. See that file.
#   -DCMAKE_MODULE_PATH=cmake  makes find_package(Lua55) resolve to cmake/FindLua55.cmake, which
#       knows where Homebrew's keg-only lua@5.5 keeps its headers.
desktop() {
    # Build the web runtime first: the desktop executable embeds its JS and wasm.
    # emsdk_env.sh runs its own `set -g`, which bash rejects; do not let that abort the build.
    set +e
    source "${EMSDK_ROOT:-$HOME/dev/ext/emsdk}/emsdk_env.sh" >/dev/null 2>&1
    set -e
    [[ -d "$megasource" ]] || { echo "missing megasource-web at $megasource (set MEGASOURCE_WEB)" >&2; exit 1; }
    emcmake cmake -S "$megasource" -B "$webtree" \
        -DCMAKE_BUILD_TYPE=Release -DMEGA_LOVE="$src" -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    cmake --build "$webtree" -j"$(sysctl -n hw.ncpu)"

    cmake -B "$tree" -S "$src" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="/opt/homebrew;/opt/homebrew/opt/openal-soft" \
        -DCMAKE_MODULE_PATH="$root/cmake" \
        -DLUA55_ROOT="${LUA55_ROOT:-/opt/homebrew/opt/lua@5.5}" \
        -DLOVE_WEB_RUNTIME_DIR="$webtree/love" \
        -DOPENAL_INCLUDE_DIR=/opt/homebrew/opt/openal-soft/include/AL \
        -DOPENAL_LIBRARY=/opt/homebrew/opt/openal-soft/lib/libopenal.dylib \
        -DCMAKE_PROJECT_INCLUDE="$root/cmake/apple-arc.cmake"
    cmake --build "$tree" -j"$(sysctl -n hw.ncpu)"

    mkdir -p "$stage"
    cp -f "$tree/love" "$stage/love"
    rm -f "$stage/libliblove.dylib" "$stage/love-web"
    echo "built: $stage/love"
    "$stage/love" --version
}

# --- run a game ---------------------------------------------------------------------------
game_dir() {
    local game="${1:-$src/demos}"
    [[ -e "$game" ]] || { echo "no such game: $game" >&2; exit 1; }
    [[ -x "$stage/love" ]] || { echo "no engine yet: ./build.sh desktop" >&2; exit 1; }
    echo "$game"
}

run() {
    local game
    game="$(game_dir "${1:-}")"
    exec "$stage/love" "$game"
}

# --- package for the web ------------------------------------------------------------------
web() {
    [[ -x "$stage/love" ]] || { echo "no engine yet: ./build.sh desktop" >&2; exit 1; }
    "$stage/love" --web-build "$@"
}

# --- tests ---------------------------------------------------------------------------
#
# Desktop: runs demos/ with LOVE2D_TEST=1, which renders a frame, prints pixel statistics
# and quits, so no window is left behind.
# Web: checks the packaged artifacts, then optionally screenshots them with agent-browser.
# Neither needs a window server, but neither proves the Metal path is sound either.
tests() {
    local which="${1:-both}"
    local port="${PORT:-8099}"
    local shot="${TMPDIR:-/tmp}/love-test.png"
    local web_out="${TMPDIR:-/tmp}/love-test-web"

    fail() { echo "FAIL: $*" >&2; exit 1; }

    test_desktop() {
        local engine="$stage/love"
        [[ -x "$engine" ]] || fail "no engine yet: ./build.sh desktop"
        echo "== desktop: $engine"
        local out
        out="$(LOVE2D_TEST=1 timeout 30 "$engine" "$src/demos" 2>&1 | grep TEST || true)"
        [[ -n "$out" ]] || fail "no screenshot statistics, the frame did not render"
        echo "$out"
        local lit
        lit="$(echo "$out" | sed -n 's/.*lit=\([0-9.]*\).*/\1/p')"
        awk -v lit="$lit" 'BEGIN { exit (lit > 0.05) ? 0 : 1 }' || fail "canvas is blank"
    }

    test_tiled() {
        echo "== lovex.tiled: loading and drawing"
        local out
        if ! out="$(timeout 30 "$stage/love" "$src/tests/lovex-tiled" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.tiled integration test failed"
        fi
        [[ "$out" == *LOVEX_TILED_TEST_OK* ]] || fail "lovex.tiled integration test did not finish"
        echo "LOVEX_TILED_TEST_OK"
    }

    test_aabb() {
        echo "== lovex.math and lovex.aabb: vectors, boxes, grid and bvh worlds"
        local out
        if ! out="$(timeout 30 "$stage/love" "$src/tests/lovex-aabb" 2>&1)"; then
            echo "$out" >&2
            fail "lovex math and aabb integration test failed"
        fi
        [[ "$out" == *LOVEX_AABB_TEST_OK* ]] || fail "lovex math and aabb integration test did not finish"
        echo "LOVEX_AABB_TEST_OK"
    }

    test_viewport() {
        echo "== lovex.viewport: canvas, camera, limits and transforms"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-viewport" 2>&1)"; then
            echo "$out"
            fail "lovex.viewport integration test failed"
        fi
        [[ "$out" == *LOVEX_VIEWPORT_TEST_OK* ]] || fail "lovex.viewport integration test did not finish"
        echo "LOVEX_VIEWPORT_TEST_OK"
    }

    test_input() {
        echo "== lovex.input: actions, contexts, pointer"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-input" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.input integration test failed"
        fi
        [[ "$out" == *LOVEX_INPUT_TEST_OK* ]] || fail "lovex.input integration test did not finish"
        echo "LOVEX_INPUT_TEST_OK"
    }

    test_util() {
        echo "== lovex.math, lovex.util and lovex.random"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-util" 2>&1)"; then
            echo "$out" >&2
            fail "lovex util test failed"
        fi
        [[ "$out" == *LOVEX_UTIL_TEST_OK* ]] || fail "lovex util test did not finish"
        echo "LOVEX_UTIL_TEST_OK"
    }

    test_render_draw() {
        echo "== lovex.render.Draw: layers, placement, viewport stack, blend and compositing"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-render-draw" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.render.Draw integration test failed"
        fi
        [[ "$out" == *LOVEX_RENDER_DRAW_TEST_OK* ]] || fail "lovex.render.Draw integration test did not finish"
        echo "LOVEX_RENDER_DRAW_TEST_OK"
    }

    test_render_screen() {
        echo "== lovex.render.ScreenManager: canvases, lifecycle, transitions and pointer composition"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-render-screen" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.render.ScreenManager integration test failed"
        fi
        [[ "$out" == *LOVEX_RENDER_SCREEN_TEST_OK* ]] || fail "lovex.render.ScreenManager integration test did not finish"
        echo "LOVEX_RENDER_SCREEN_TEST_OK"
    }

    test_tween() {
        echo "== lovex.tween: easing functions"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-tween" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.tween integration test failed"
        fi
        [[ "$out" == *LOVEX_TWEEN_TEST_OK* ]] || fail "lovex.tween integration test did not finish"
        echo "LOVEX_TWEEN_TEST_OK"
    }

    test_post() {
        echo "== lovex.post: effects, custom shaders and chain canvases"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-post" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.post integration test failed"
        fi
        [[ "$out" == *LOVEX_POST_TEST_OK* ]] || fail "lovex.post integration test did not finish"
        echo "LOVEX_POST_TEST_OK"
    }

    test_sprite() {
        echo "== lovex.graphics.newSprite: frames, settings and transform composition"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-sprite" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.graphics.newSprite integration test failed"
        fi
        [[ "$out" == *LOVEX_SPRITE_TEST_OK* ]] || fail "lovex.graphics.newSprite integration test did not finish"
        echo "LOVEX_SPRITE_TEST_OK"
    }

    test_anim() {
        echo "== lovex.graphics.newClip: grid clips, sequences and time"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-anim" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.graphics.newClip integration test failed"
        fi
        [[ "$out" == *LOVEX_ANIM_TEST_OK* ]] || fail "lovex.graphics.newClip integration test did not finish"
        echo "LOVEX_ANIM_TEST_OK"
    }

    test_graphics() {
        echo "== lovex.graphics: ninepatch drawing"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-graphics" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.graphics integration test failed"
        fi
        [[ "$out" == *LOVEX_GRAPHICS_TEST_OK* ]] || fail "lovex.graphics integration test did not finish"
        echo "LOVEX_GRAPHICS_TEST_OK"
    }

    test_text() {
        echo "== lovex.text: rich styled wrapping and RenderedText drawing"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-text" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.text integration test failed"
        fi
        [[ "$out" == *LOVEX_TEXT_TEST_OK* ]] || fail "lovex.text integration test did not finish"
        echo "LOVEX_TEXT_TEST_OK"
    }

    test_array() {
        echo "== lovex.array: typed, bool and vector arrays"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-array" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.array integration test failed"
        fi
        [[ "$out" == *LOVEX_ARRAY_TEST_OK* ]] || fail "lovex.array integration test did not finish"
        echo "LOVEX_ARRAY_TEST_OK"
    }

    test_json() {
        echo "== lovex.json: strings, files, null and markers"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-json" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.json integration test failed"
        fi
        [[ "$out" == *LOVEX_JSON_TEST_OK* ]] || fail "lovex.json integration test did not finish"
        echo "LOVEX_JSON_TEST_OK"
    }

    test_debug() {
        echo "== lovex.debug: logging, spans, captures, REPL, UI and server lifecycle"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-debug" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.debug integration test failed"
        fi
        [[ "$out" == *LOVEX_DEBUG_TEST_OK* ]] || fail "lovex.debug integration test did not finish"
        echo "LOVEX_DEBUG_TEST_OK"
    }

    test_gui_imgui() {
        echo "== lovex.gui.imgui: context, widgets and screen-space rendering"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-gui-imgui" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.gui.imgui integration test failed"
        fi
        [[ "$out" == *LOVEX_GUI_IMGUI_TEST_OK* ]] || fail "lovex.gui.imgui integration test did not finish"
        echo "LOVEX_GUI_IMGUI_TEST_OK"
    }

    test_gui_simple() {
        echo "== lovex.gui.simple: declarative rows, controls and values"
        local out
        if ! out="$(timeout 30 "$stage/love" --quit-on-error "$src/tests/lovex-gui-simple" 2>&1)"; then
            echo "$out" >&2
            fail "lovex.gui.simple integration test failed"
        fi
        [[ "$out" == *LOVEX_GUI_SIMPLE_TEST_OK* ]] || fail "lovex.gui.simple integration test did not finish"
        echo "LOVEX_GUI_SIMPLE_TEST_OK"
    }

    test_web() {
        echo "== web: embedded packager"
        rm -rf "$web_out"
        "$stage/love" --web-build "$src/demos" "$web_out" >/dev/null

        # Structural checks: a real wasm module, a zip that holds the game, a page that loads both.
        [[ "$(head -c 4 "$web_out/love.wasm" | xxd -p)" == "0061736d" ]] || fail "love.wasm is not a wasm module"
        local listing
        listing="$(unzip -l "$web_out/game.data")"
        [[ "$listing" == *main.lua* ]] || fail "game.data does not contain main.lua"
        grep -q "game.js" "$web_out/index.html" || fail "index.html does not load game.js"
        grep -q "love.wasm" "$web_out/love.js" || fail "love.js does not reference love.wasm"
        echo "artifacts: $(ls -1 "$web_out" | tr '\n' ' ')"

        # Standalone Lua files are packaged as main.lua.
        local file_out="${web_out}-file"
        rm -rf "$file_out"
        "$stage/love" --web-build "$src/demos/aabb.lua" "$file_out" >/dev/null
        unzip -l "$file_out/game.data" | grep -q 'main.lua' || fail "standalone Lua file was not packaged as main.lua"
        echo "standalone Lua packaging OK"

        if [[ "${TEST_BROWSER:-0}" == "1" ]]; then
            command -v agent-browser >/dev/null || fail "agent-browser not installed"
            ( cd "$web_out" && exec python3 -m http.server "$port" >/dev/null 2>&1 ) &
            local server=$!
            trap 'kill $server 2>/dev/null || true' RETURN
            sleep 1
            agent-browser open "http://localhost:$port" >/dev/null
            agent-browser wait 8000 >/dev/null
            agent-browser screenshot "$shot" >/dev/null
            agent-browser close >/dev/null 2>&1 || true
            local mean
            mean="$(magick "$shot" -colorspace gray -format "%[fx:mean]" info:)"
            echo "mean brightness: $mean (screenshot: $shot)"
            awk -v m="$mean" 'BEGIN { exit (m > 0.01) ? 0 : 1 }' || fail "page is black, the wasm build did not run"
        else
            echo "browser check skipped; TEST_BROWSER=1 to screenshot it with agent-browser"
        fi
    }

    case "$which" in
        desktop) test_desktop ;;
        tiled) test_tiled ;;
        aabb) test_aabb ;;
        viewport) test_viewport ;;
        input) test_input ;;
        util) test_util ;;
        tween) test_tween ;;
        post) test_post ;;
        debug) test_debug ;;
        graphics) test_graphics ;;
        sprite) test_sprite ;;
        anim) test_anim ;;
        text) test_text ;;
        render) test_render_draw; test_render_screen ;;
        render-draw) test_render_draw ;;
        render-screen) test_render_screen ;;
        array) test_array ;;
        json) test_json ;;
        imgui|gui-imgui) test_gui_imgui ;;
        gui-simple|simple) test_gui_simple ;;
        gui) test_gui_imgui; test_gui_simple ;;
        web) test_web ;;
        both) test_desktop; test_tiled; test_aabb; test_viewport; test_input; test_util; test_tween; test_post; test_debug; test_graphics; test_sprite; test_anim; test_text; test_render_draw; test_render_screen; test_array; test_json; test_gui_imgui; test_gui_simple; test_web ;;
        *) usage; exit 1 ;;
    esac

    echo OK
}

case "${1:-desktop}" in
    desktop) desktop ;;
    run) shift; run "$@" ;;
    web) shift; web "$@" ;;
    tests) shift; tests "$@" ;;
    -h|--help|help) usage ;;
    *) echo "unknown argument: $1" >&2; usage; exit 1 ;;
esac
