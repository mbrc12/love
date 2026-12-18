-- lovex.text: rich styled wrapping, RenderedText output and drawing.

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error")
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

local function concatSpanTexts(spans)
    local parts = {}
    for i, span in ipairs(spans) do
        parts[i] = span.text
    end
    return table.concat(parts)
end

local function lineText(line)
    return concatSpanTexts(line.spans)
end

local function renderToImage(rendered, width, height, x, y, mode)
    local canvas = love.graphics.newCanvas(width, height)
    love.graphics.setCanvas(canvas)
    love.graphics.clear(0, 0, 0, 1)
    love.graphics.setColor(1, 1, 1, 1)
    rendered:draw(x or 0, y or 0, mode)
    love.graphics.setCanvas()
    local image = love.graphics.readbackTexture(canvas)
    canvas = nil
    return image
end

local function litBounds(image, y0, y1)
    local minX, maxX = nil, nil
    local minY, maxY = nil, nil
    for y = y0, y1 - 1 do
        for x = 0, image:getWidth() - 1 do
            local r, g, b, a = image:getPixel(x, y)
            if (r + g + b) * a > 0.02 then
                minX = minX and math.min(minX, x) or x
                maxX = maxX and math.max(maxX, x) or x
                minY = minY and math.min(minY, y) or y
                maxY = maxY and math.max(maxY, y) or y
            end
        end
    end
    return minX, maxX, minY, maxY
end

function love.load()
    assert(type(lovex.text) == "table")
    assert(type(lovex.text.render) == "function")

    local font = love.graphics.newFont(16)
    local fontHeight = font:getHeight()
    assert(fontHeight > 0)

    -- Basic styles, concatenation, line layout and height.
    local white = { color = { 1, 1, 1, 1 } }
    local red = { color = { 1, 0.25, 0.25, 1 }, wave = { amplitude = 3 } }
    local spans = {
        { "When ", white },
        { "cursed", red },
        { " you are unable to stand on platforms.", white },
    }
    local fullWidth = font:getWidth("When cursed you are unable to stand on platforms.") + 20
    local rendered = lovex.text.render(spans, fullWidth, 2, font, "left")
    assert(rendered.width == fullWidth)
    assert(rendered.lineGap == 2)
    assert(rendered.align == "left")
    assert(rendered.font == font)
    assert(rendered.lineHeight == fontHeight)
    assert(rendered:height() == fontHeight)
    assert(#rendered.lines == 1)
    local line = rendered.lines[1]
    assert(line.y == 0 and line.height == fontHeight)
    assert(line.width <= fullWidth + 0.01)
    assert(#line.spans == 3)
    assert(line.spans[1].text == "When ")
    assert(line.spans[2].text == "cursed")
    assert(line.spans[2].style.color[1] == 1)
    assert(math.abs(line.spans[2].style.color[2] - 0.25) < 1e-6)
    assert(line.spans[2].style.wave.amplitude == 3)
    assert(line.spans[2].y == line.y)
    assert(concatSpanTexts(line.spans) == "When cursed you are unable to stand on platforms.")

    -- Style snapshots are copied in both directions.
    red.color[2] = 0.9
    red.wave.amplitude = 99
    local snapshot = rendered.lines[1].spans[2]
    assert(math.abs(snapshot.style.color[2] - 0.25) < 1e-6)
    assert(snapshot.style.wave.amplitude == 3)
    snapshot.style.color[2] = 0.0
    snapshot.style.wave.amplitude = 0
    assert(math.abs(rendered.lines[1].spans[2].style.color[2] - 0.25) < 1e-6)
    assert(rendered.lines[1].spans[2].style.wave.amplitude == 3)

    -- Default style and named color fields.
    local named = lovex.text.render({ { "spin", { color = { r = 0.5, g = 0.25, b = 0.75 } } } }, 200, 0, font)
    local namedStyle = named.lines[1].spans[1].style
    assert(namedStyle.color[1] == 0.5 and namedStyle.color[2] == 0.25 and namedStyle.color[3] == 0.75 and namedStyle.color[4] == 1)
    local defaultStyled = lovex.text.render({ { "plain" } }, 200, 0, font)
    assert(defaultStyled.lines[1].spans[1].style.color[1] == 1 and defaultStyled.lines[1].spans[1].style.color[4] == 1)

    -- Explicit newlines, empty lines, trailing newline, empty input.
    local multiline = lovex.text.render({ { "a\n\nb" } }, 200, 3, font)
    assert(#multiline.lines == 3)
    assert(lineText(multiline.lines[1]) == "a")
    assert(lineText(multiline.lines[2]) == "")
    assert(#multiline.lines[2].spans == 0)
    assert(lineText(multiline.lines[3]) == "b")
    local step = fontHeight + 3
    assert(multiline.lines[1].y == 0)
    assert(multiline.lines[2].y == step)
    assert(multiline.lines[3].y == step * 2)
    assert(multiline:height() == step * 2 + fontHeight)

    local trailing = lovex.text.render({ { "a\n" } }, 200, 0, font)
    assert(#trailing.lines == 2)
    assert(lineText(trailing.lines[1]) == "a")
    assert(lineText(trailing.lines[2]) == "")
    assert(trailing:height() == fontHeight * 2)

    local empty = lovex.text.render({}, 100, 4, font)
    assert(#empty.lines == 0)
    assert(empty:height() == 0)
    assert(empty:draw(0, 0) == nil)

    -- Wrapping across concatenated spans, including mid-word style boundaries.
    local wrapWidth = font:getWidth("hello world") + 2
    local wrapped = lovex.text.render({
        { "hello", white },
        { " world once more", red },
    }, wrapWidth, 1, font, "left")
    assert(#wrapped.lines >= 2)
    assert(lineText(wrapped.lines[1]) == "hello" or lineText(wrapped.lines[1]) == "hello world")
    for _, l in ipairs(wrapped.lines) do
        assert(l.width <= wrapWidth + 0.01, "line width exceeded wrap width")
    end

    local midword = lovex.text.render({
        { "hello", white },
        { " world", red },
    }, font:getWidth("hello world") + 1, 0, font)
    assert(#midword.lines == 1)
    assert(midword.lines[1].spans[1].text == "hello")
    assert(midword.lines[1].spans[2].text == " world")

    -- Over-wide word splitting.
    local longText = "abcdefghijklmnopqrstuvwxyz"
    local narrow = font:getWidth("abc") + 2
    local longRendered = lovex.text.render({ { longText } }, narrow, 0, font)
    assert(#longRendered.lines >= 2)
    local joined = {}
    for _, l in ipairs(longRendered.lines) do
        assert(#l.spans >= 1)
        joined[#joined + 1] = lineText(l)
        assert(l.width <= narrow + 0.01, "split line must fit width")
    end
    assert(table.concat(joined) == longText)

    -- Unicode text.
    local unicode = lovex.text.render({ { "héllo → world" } }, 300, 0, font)
    assert(lineText(unicode.lines[1]) == "héllo → world")

    -- Draw alignment modes against a canvas.
    local text = lovex.text.render({ { "HH" } }, 200, 0, font, "left")
    local leftImg = renderToImage(text, 200, fontHeight)
    local leftMin, leftMax = litBounds(leftImg, 0, fontHeight)
    assert(leftMin and leftMax)

    local centered = lovex.text.render({ { "HH" } }, 200, 0, font, "center")
    local centerImg = renderToImage(centered, 200, fontHeight)
    local centerMin, centerMax = litBounds(centerImg, 0, fontHeight)
    assert(centerMin and centerMax)
    assert(centerMin > leftMin)
    local centerMid = (centerMin + centerMax) / 2
    assert(math.abs(centerMid - 100) <= 3, ("center misaligned: %s"):format(centerMid))

    local rightAligned = lovex.text.render({ { "HH" } }, 200, 0, font, "right")
    local rightImg = renderToImage(rightAligned, 200, fontHeight)
    local rightMin, rightMax = litBounds(rightImg, 0, fontHeight)
    assert(rightMin and rightMax)
    assert(rightMin > centerMin)
    assert(rightMax <= 199 and rightMax >= 195)

    -- Draw anchor modes shift the rendered layout box (width x height).
    local boxW, boxH = 200, fontHeight * 2 + 4
    local baseImg = renderToImage(centered, boxW, boxH, 0, 0, "topleft")
    local bMinX, bMaxX, bMinY, bMaxY = litBounds(baseImg, 0, boxH)
    assert(bMinX and bMaxX and bMinY and bMaxY)
    local centerAnchorImg = renderToImage(centered, boxW, boxH, boxW / 2, boxH / 2, "center")
    local cMinX, cMaxX, cMinY, cMaxY = litBounds(centerAnchorImg, 0, boxH)
    assert(cMinX and cMaxX and cMinY and cMaxY)
    assert(math.abs((cMinX + cMaxX) / 2 - boxW / 2) <= 3, "center anchor x mismatch")
    assert(math.abs((cMinY + cMaxY) / 2 - boxH / 2) <= 3, "center anchor y mismatch")
    local rightBaseImg = renderToImage(rightAligned, boxW, boxH, 0, 0, "topleft")
    local rbMinX, rbMaxX, rbMinY, rbMaxY = litBounds(rightBaseImg, 0, boxH)
    assert(rbMinX and rbMaxX and rbMinY and rbMaxY)
    local botRightImg = renderToImage(rightAligned, boxW, boxH, boxW, boxH, "botright")
    local brMinX, brMaxX, brMinY, brMaxY = litBounds(botRightImg, 0, boxH)
    assert(brMinX and brMaxX and brMinY and brMaxY)
    assert(math.abs(brMinX - rbMinX) <= 1 and math.abs(brMaxX - rbMaxX) <= 1)
    local bottomShift = boxH - rightAligned:height()
    assert(math.abs((brMinY - rbMinY) - bottomShift) <= 1, "botright anchor y mismatch")
    assert(math.abs((brMaxY - rbMaxY) - bottomShift) <= 1, "botright anchor y mismatch")
    local topRightImg = renderToImage(rightAligned, boxW, boxH, boxW, 0, "topright")
    local trMinX, trMaxX, trMinY, trMaxY = litBounds(topRightImg, 0, boxH)
    assert(trMinX and trMaxX and trMinY and trMaxY)
    assert(math.abs(trMinX - rbMinX) <= 1 and math.abs(trMinY - rbMinY) <= 1)
    local defaultImg = renderToImage(centered, boxW, boxH, 0, 0)
    local dMinX, dMaxX, dMinY, dMaxY = litBounds(defaultImg, 0, boxH)
    assert(dMinX == bMinX and dMaxX == bMaxX and dMinY == bMinY and dMaxY == bMaxY)

    -- Justify: first wrapped line stretches, final line stays left.
    local justifyText = "aa bb cc dd ee ff gg hh ii jj kk ll mm nn"
    local justifyWidth = font:getWidth("aa bb cc dd ee ff") + 20
    local leftWrapped = lovex.text.render({ { justifyText } }, justifyWidth, 2, font, "left")
    local justified = lovex.text.render({ { justifyText } }, justifyWidth, 2, font, "justify")
    assert(#justified.lines == #leftWrapped.lines)
    assert(#justified.lines >= 2)
    local hLeft = #leftWrapped.lines * (fontHeight + 2)
    local leftWrapImg = renderToImage(leftWrapped, math.ceil(justifyWidth), hLeft)
    local justWrapImg = renderToImage(justified, math.ceil(justifyWidth), hLeft)
    local _, leftFirstMax = litBounds(leftWrapImg, 0, fontHeight)
    local _, justFirstMax = litBounds(justWrapImg, 0, fontHeight)
    assert(justFirstMax >= leftFirstMax + 4, "justified line should stretch")
    local lastY = (#justified.lines - 1) * (fontHeight + 2)
    local lastLeftMin = litBounds(leftWrapImg, lastY, lastY + fontHeight)
    local lastJustMin, lastJustMax = litBounds(justWrapImg, lastY, lastY + fontHeight)
    local _, lastLeftMax = litBounds(leftWrapImg, lastY, lastY + fontHeight)
    assert(lastJustMin and lastJustMax)
    assert(lastJustMax < math.ceil(justifyWidth) - 2, "last justified line should stay left")
    assert(math.abs(lastJustMax - lastLeftMax) <= 2 or lastLeftMax == nil)
    assert(lastLeftMin and lastJustMin)

    -- Drawing respects active canvas and preserves color/font/transform state.
    local originalFont = love.graphics.getFont()
    local colorFont = love.graphics.newFont(12)
    love.graphics.setFont(colorFont)
    love.graphics.setColor(0.5, 0.25, 0.75, 1)
    local stateCanvas = love.graphics.newCanvas(80, 40)
    love.graphics.setCanvas(stateCanvas)
    love.graphics.setColor(1, 0.5, 0.25, 0.75)
    local r0, g0, b0, a0 = love.graphics.getColor()
    text:draw(5, 5)
    assert(love.graphics.getCanvas() == stateCanvas)
    assert(love.graphics.getFont() == colorFont)
    local r1, g1, b1, a1 = love.graphics.getColor()
    assert(r1 == r0 and g1 == g0 and b1 == b0 and a1 == a0)
    love.graphics.setCanvas()
    love.graphics.setFont(originalFont)
    love.graphics.setColor(1, 1, 1, 1)

    -- Style functions: color, wave, shake and custom style callbacks.
    local style = lovex.text.style
    assert(type(style) == "table")
    assert(type(style.color) == "function" and type(style.wave) == "function" and type(style.shake) == "function")

    local redStyle = style.color({ 1, 0, 0, 1 })
    assert(type(redStyle) == "function")
    local colored = lovex.text.render({ { "RED", redStyle } }, 100, 0, font)
    assert(colored.lines[1].spans[1].style == redStyle)
    local redImg = renderToImage(colored, 60, fontHeight)
    local sawRed = false
    for y = 0, fontHeight - 1 do
        for x = 0, 59 do
            local r, g, b, a = redImg:getPixel(x, y)
            if a > 0.2 and r > g + 0.1 and r > b + 0.1 then
                sawRed = true
            end
        end
    end
    assert(sawRed, "color style should draw red pixels")

    local waveStyle = style.wave({ amplitude = 2, wavelength = 12, speed = 0, phase = math.pi / 2 })
    local shakeStyle = style.shake({ amplitude = 2, speed = 30, seed = 7 })
    assert(type(waveStyle) == "function" and type(shakeStyle) == "function")
    local waved = lovex.text.render({ { "WAVE", waveStyle } }, 150, 0, font)
    local shaken = lovex.text.render({ { "SHAKE", shakeStyle } }, 150, 0, font)
    assert(waved.lines[1].spans[1].style == waveStyle)
    assert(shaken.lines[1].spans[1].style == shakeStyle)
    local waveImg = renderToImage(waved, 150, fontHeight + 8)
    local shakeImg = renderToImage(shaken, 150, fontHeight + 8)
    local _, waveMax = litBounds(waveImg, 0, fontHeight + 8)
    local _, shakeMax = litBounds(shakeImg, 0, fontHeight + 8)
    assert(waveMax and shakeMax)

    -- Styled spans must keep their shaped layout width (no overlap into next spans).
    local plainW = lovex.text.render({ { "WWWW." } }, 200, 0, font)
    local waveW = lovex.text.render({ { "WWWW.", style.wave({ amplitude = 2 }) } }, 200, 0, font)
    local plainWImg = renderToImage(plainW, 200, fontHeight + 8)
    local waveWImg = renderToImage(waveW, 200, fontHeight + 8)
    local _, plainWMax = litBounds(plainWImg, 0, fontHeight + 8)
    local _, waveWMax = litBounds(waveWImg, 0, fontHeight + 8)
    assert(plainWMax and waveWMax)
    assert(waveWMax <= plainWMax + 1, "wave span should not overflow its layout width")

    -- Style functions draw directly with the current font and restore it.
    local calls = {}
    local customStyle = function(text, x, y)
        calls[#calls + 1] = { text = text, x = x, y = y, font = love.graphics.getFont() }
        love.graphics.print(text, x, y)
    end
    local customRendered = lovex.text.render({ { "custom", customStyle } }, 150, 0, font)
    local customCanvas = love.graphics.newCanvas(120, fontHeight)
    love.graphics.setCanvas(customCanvas)
    love.graphics.setColor(1, 1, 1, 1)
    customRendered:draw(7, 9)
    assert(love.graphics.getCanvas() == customCanvas)
    love.graphics.setCanvas()
    assert(#calls == 1)
    assert(calls[1].text == "custom")
    assert(math.abs(calls[1].x - 7) < 0.01 and math.abs(calls[1].y - 9) < 0.01)
    assert(calls[1].font == font)

    -- Mixed table/function styles in one line.
    local mixed = lovex.text.render({
        { "mix ", { color = { 0.2, 0.8, 0.9, 1 } } },
        { "wave", style.wave({ amplitude = 1 }) },
    }, 150, 0, font)
    assert(#mixed.lines[1].spans == 2)
    assert(type(mixed.lines[1].spans[1].style) == "table")
    assert(mixed.lines[1].spans[2].style == mixed.lines[1].spans[2].style)
    assert(renderToImage(mixed, 150, fontHeight + 4) ~= nil)

    -- Typewriter with a function style callback.
    local twCalls = {}
    local twStyle = function(text, x, y)
        twCalls[#twCalls + 1] = text
        love.graphics.print(text, x, y)
    end
    local twFunction = lovex.text.render({ { "ab", twStyle } }, 100, 0, font)
    local twFunctionAnim = twFunction:typewriter(1)
    local twCanvas = love.graphics.newCanvas(100, fontHeight)
    love.graphics.setCanvas(twCanvas)
    love.graphics.setColor(1, 1, 1, 1)
    twFunctionAnim(0):draw(0, 0)
    twFunctionAnim(1):draw(0, 0)
    love.graphics.setCanvas()
    assert(twCalls[1] == "a")
    assert(twCalls[2] == "ab")

    -- Typewriter AnimatedText: one char at t=0, then charsPerSec characters per second.
    local typed = lovex.text.render({
        { "ab", { color = { 1, 0, 0, 1 } } },
        { "\ncd", { color = { 0.5, 1, 0.5, 1 } } },
    }, 100, 0, font)
    assert(typed:height() == fontHeight * 2)
    local tw = typed:typewriter(1.0)
    local v0 = tw(0)
    assert(concatSpanTexts(v0.lines[1].spans) == "a")
    assert(v0.lines[1].spans[1].style.color[1] == 1)
    assert(#v0.lines[2].spans == 0)
    assert(v0:height() == typed:height())
    assert(v0.lines[1].width == typed.lines[1].width)
    assert(concatSpanTexts(tw(0.99).lines[1].spans) == "a")
    assert(concatSpanTexts(tw(1.0).lines[1].spans) == "ab")
    assert(concatSpanTexts(tw(2.0).lines[1].spans) == "ab")
    assert(concatSpanTexts(tw(2.0).lines[2].spans) == "c")
    assert(concatSpanTexts(tw(3.0).lines[2].spans) == "cd")
    assert(concatSpanTexts(tw(99).lines[2].spans) == "cd")
    assert(concatSpanTexts(tw(-1).lines[1].spans) == "")
    assert(tw(0) == tw(0.5), "same visible count reuses the cached RenderedText view")
    assert(tw:render(2.0) == tw(2.0))

    -- Typewriter view draws only visible glyphs.
    local partialImg = renderToImage(tw(0), 100, fontHeight)
    local fullTypeImg = renderToImage(tw(10), 100, fontHeight)
    local pMin, pMax = litBounds(partialImg, 0, fontHeight)
    local fMin, fMax = litBounds(fullTypeImg, 0, fontHeight)
    assert(pMin and pMax and fMin and fMax)
    assert(pMax < fMax, "partial typewriter view should draw fewer glyphs")

    -- Unicode prefixes count codepoints, not bytes.
    local uni = lovex.text.render({ { "hé" } }, 100, 0, font)
    local uniTw = uni:typewriter(2.0)
    assert(concatSpanTexts(uniTw(0).lines[1].spans) == "h")
    assert(concatSpanTexts(uniTw(0.49).lines[1].spans) == "h")
    assert(concatSpanTexts(uniTw(0.5).lines[1].spans) == "hé")
    assert(concatSpanTexts(uniTw(2.0).lines[1].spans) == "hé")
    assert(uni:typewriter(0)(0):height() == uni:height())
    assert(concatSpanTexts(uni:typewriter(0)(0).lines[1].spans) == "hé")

    -- Custom AnimatedText from a Lua function.
    local custom = lovex.text.newAnimated(function(time)
        return lovex.text.render({ { time >= 5 and "late" or "early" } }, 100, 0, font)
    end)
    assert(concatSpanTexts(custom(1).lines[1].spans) == "early")
    assert(concatSpanTexts(custom:render(6).lines[1].spans) == "late")

    -- Validation errors.
    expectError(function() lovex.text.render("nope", 100, 0, font) end, "spans")
    expectError(function() lovex.text.render({}, 0, 0, font) end, "width")
    expectError(function() lovex.text.render({}, math.huge, 0, font) end, "width")
    expectError(function() lovex.text.render({}, 100, -1, font) end, "lineGap")
    expectError(function() lovex.text.render({}, 100, 0, {}) end, "font")
    expectError(function() lovex.text.render({}, 100, 0, font, "middle") end, "align")
    expectError(function() lovex.text.render({ 5 }, 100, 0, font) end, "span 1")
    expectError(function() lovex.text.render({ { {} } }, 100, 0, font) end, "text")
    expectError(function() lovex.text.render({ { text = "legacy" } }, 100, 0, font) end, "list")
    expectError(function() lovex.text.render({ { "x", nil, "extra" } }, 100, 0, font) end, "list")
    expectError(function() lovex.text.render({ { "x", {} , "extra" } }, 100, 0, font) end, "list")
    expectError(function() lovex.text.render({ { "x", 1 } }, 100, 0, font) end, "function or table")
    expectError(function() lovex.text.render({ { "x", { color = "red" } } }, 100, 0, font) end, "color")
    expectError(function() lovex.text.render({ { "x", { color = { 2, 0, 0 } } } }, 100, 0, font) end, "between 0 and 1")
    expectError(function() lovex.text.render({ { "x", { color = { 1, 0 } } } }, 100, 0, font) end, "blue")
    expectError(function() style.color("red") end, "color")
    expectError(function() style.color({ 1, 0, 2 }) end, "blue")
    expectError(function() style.wave(5) end, "params")
    expectError(function() style.wave({ wavelength = 0 }) end, "wavelength")
    expectError(function() style.wave({ amplitude = -1 }) end, "amplitude")
    expectError(function() style.wave({ nope = 1 }) end, "unknown")
    expectError(function() style.shake({ amplitude = -1 }) end, "amplitude")
    expectError(function() style.shake({ speed = -1 }) end, "speed")
    expectError(function() style.shake({ nope = 1 }) end, "unknown")
    expectError(function() redStyle("x", 0, 0 / 0) end, "finite")
    local failingStyle = lovex.text.render({ { "x", function() error("style boom") end } }, 100, 0, font)
    expectError(function() failingStyle:draw(0, 0) end, "style boom")
    expectError(function() text:draw("a", 0) end, "x and y")
    expectError(function() text:draw(0, 0, "middle") end, "mode")
    expectError(function() text:draw(0, 0, 5) end, "mode")
    expectError(function() text.lines = {} end, "read-only")
    expectError(function() typed:typewriter(-1) end, "charsPerSec")
    expectError(function() typed:typewriter("fast") end, "charsPerSec")
    expectError(function() tw("later") end, "time")
    expectError(function() tw(1 / 0) end, "time")
    expectError(function() tw.foo = 1 end, "read-only")
    expectError(function() lovex.text.newAnimated(5) end, "function")
    local badReturn = lovex.text.newAnimated(function() return "nope" end)
    expectError(function() badReturn(0) end, "RenderedText")
    local badFn = lovex.text.newAnimated(function() error("boom") end)
    expectError(function() badFn(0) end, "boom")

    rendered = nil
    named = nil
    defaultStyled = nil
    multiline = nil
    trailing = nil
    empty = nil
    wrapped = nil
    midword = nil
    longRendered = nil
    unicode = nil
    text = nil
    centered = nil
    rightAligned = nil
    leftWrapped = nil
    justified = nil
    leftImg = nil
    centerImg = nil
    rightImg = nil
    leftWrapImg = nil
    justWrapImg = nil
    redStyle = nil
    colored = nil
    redImg = nil
    waveStyle = nil
    shakeStyle = nil
    waved = nil
    shaken = nil
    waveImg = nil
    shakeImg = nil
    plainW = nil
    waveW = nil
    plainWImg = nil
    waveWImg = nil
    customStyle = nil
    customRendered = nil
    customCanvas = nil
    mixed = nil
    twStyle = nil
    twFunction = nil
    twFunctionAnim = nil
    twCanvas = nil
    failingStyle = nil
    typed = nil
    tw = nil
    v0 = nil
    partialImg = nil
    fullTypeImg = nil
    uni = nil
    uniTw = nil
    custom = nil
    badReturn = nil
    badFn = nil
    collectgarbage()

    print("LOVEX_TEXT_TEST_OK")
    love.event.quit()
end
