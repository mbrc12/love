-- lovex.text demo: rich styled wrapping, alignment modes and RenderedText drawing.
-- Run with: ./build/love love/demos/text
-- Web:      ./build/love --web love/demos/text

local palette = {
    bg = { 0.055, 0.065, 0.085, 1 },
    panel = { 0.085, 0.100, 0.128, 1 },
    border = { 0.22, 0.27, 0.34, 1 },
    guide = { 0.78, 0.52, 0.66, 0.45 },
    text = { 0.92, 0.90, 0.86, 1 },
    muted = { 0.55, 0.59, 0.65, 1 },
    rose = { 0.86, 0.57, 0.70, 1 },
    teal = { 0.49, 0.72, 0.71, 1 },
    sand = { 0.86, 0.73, 0.56, 1 },
    sage = { 0.60, 0.76, 0.60, 1 },
}

local ALIGN_MODES = { "left", "center", "right", "justify" }
local FONT_NAMES = { "Pixellari", "Monogram" }

local style = lovex.text.style
local roseStyle = style.color(palette.rose)
local textStyle = style.color(palette.text)
local tealStyle = style.color(palette.teal)
local sandStyle = style.color(palette.sand)
local sageStyle = style.color(palette.sage)
local mutedStyle = style.color(palette.muted)
local waveStyle = style.wave({ amplitude = 1, wavelength = 100, speed = 0.7 })
local shakeStyle = style.shake({ amplitude = 1.5, speed = 22, seed = 3 })

local SPANS = {
    { "wave", waveStyle },
    { " and ", textStyle },
    { "shake", shakeStyle },
    { " are style functions.\n", textStyle },
    { "lovex.text ", roseStyle },
    { "wraps styled spans as ", textStyle },
    { "one continuous stream", tealStyle },
    { ". A ", textStyle },
    { "style change", sandStyle },
    { " never causes a break, and ", textStyle },
    { "kerning survives across colors. ", waveStyle },
    { "Switch modes", sageStyle },
    { ", adjust the width or line gap, and toggle between Pixellari and Monogram. ", textStyle },
    { "RenderedText:draw(x, y)", tealStyle },
    { " uses the active color, transform and canvas state.", textStyle },
}

local function buildForm()
    return {
        "Layout",
        { "Wrap width", { "slider", min = 220, max = 620, value = 460, format = "%.0f" }, "width" },
        { "Line gap", { "slider", min = 0, max = 24, value = 6, format = "%.0f" }, "lineGap" },
        { "Align", { "combo", items = ALIGN_MODES, value = 1 }, "align" },
        { "Font", { "combo", items = FONT_NAMES, value = 1 }, "font" },
        { "Font size", { "slider", min = 10, max = 48, value = 26, format = "%.0f" }, "fontSize" },
        { "Typewriter", { "checkbox", value = true }, "typewriter" },
        { "Chars/sec", { "slider", min = 4, max = 120, value = 40, format = "%.0f" }, "charsPerSec" },
        lovex.gui.simple.separator(),
        "Re-renders when a value changes.",
    }
end

function love.load()
    local pixellariTitle = love.graphics.newFont("assets/Pixellari.ttf", 44)
    local monogramSmall = love.graphics.newFont("assets/monogram.ttf", 18)

    local bodyFonts = {}
    local function bodyFont(fontInfo, size)
        local key = fontInfo.name .. ":" .. size
        if not bodyFonts[key] then
            bodyFonts[key] = love.graphics.newFont(fontInfo.path, size)
        end
        return bodyFonts[key]
    end

    local title = lovex.text.render({
        { "lovex", roseStyle },
        { ".", textStyle },
        { "text", tealStyle },
    }, 600, 0, pixellariTitle, "left")

    local fonts = {
        { name = "Pixellari", path = "assets/Pixellari.ttf" },
        { name = "Monogram", path = "assets/monogram.ttf" },
    }

    local gui = lovex.gui.simple.new({ theme = "dark", fontSize = 16 })
    local form = buildForm()
    local state = {
        width = 460, lineGap = 6, align = 1, font = 1, fontSize = 26,
        typewriter = true, charsPerSec = 40,
        time = 0, duration = 1,
    }
    local rendered = nil
    local animated = nil

    local function characterCount(text)
        local total = 0
        for _, line in ipairs(text.lines) do
            for _, span in ipairs(line.spans) do
                total = total + (utf8 and utf8.len(span.text) or #span.text)
            end
        end
        return total
    end

    function love.update(dt)
        lovex.gui.update(dt)
        local values = gui:form(form, { id = "text-demo", title = "Controls", x = 750, y = 24, width = 330 })
        local fontSize = math.floor(values.fontSize + 0.5)
        if values.width ~= state.width or values.lineGap ~= state.lineGap
            or values.align ~= state.align or values.font ~= state.font
            or fontSize ~= state.fontSize
            or values.typewriter ~= state.typewriter or values.charsPerSec ~= state.charsPerSec
            or rendered == nil then
            state.width = values.width
            state.lineGap = values.lineGap
            state.align = values.align
            state.font = values.font
            state.fontSize = fontSize
            state.typewriter = values.typewriter
            state.charsPerSec = values.charsPerSec
            local selected = fonts[state.font]
            local font = bodyFont(selected, state.fontSize)
            rendered = lovex.text.render(SPANS, state.width, state.lineGap, font, ALIGN_MODES[state.align])
            animated = rendered:typewriter(state.charsPerSec)
            state.duration = (state.charsPerSec > 0 and characterCount(rendered) / state.charsPerSec or 0) + 1.5
            state.time = 0
        end
        if state.typewriter then
            state.time = state.time + dt
            if state.time > state.duration then
                state.time = state.time % state.duration
            end
        end
    end

    function love.draw()
        local winW, winH = love.graphics.getDimensions()
        love.graphics.setColor(palette.bg)
        love.graphics.rectangle("fill", 0, 0, winW, winH)

        love.graphics.setColor(palette.panel)
        love.graphics.rectangle("fill", 36, 26, 680, 104, 10, 10)
        love.graphics.setColor(palette.border)
        love.graphics.setLineWidth(1)
        love.graphics.rectangle("line", 36, 26, 680, 104, 10, 10)

        love.graphics.setColor(1, 1, 1, 1)
        title:draw(56, 42)

        local selected = fonts[state.font]
        local font = bodyFont(selected, state.fontSize)
        local mode = state.typewriter and ("typewriter " .. string.format("%.0f/s %.2fs", state.charsPerSec, state.time)) or "static"
        local header = lovex.text.render({
            { selected.name .. " " .. state.fontSize .. "px", mutedStyle },
            { "   " .. state.width .. "px   gap " .. state.lineGap .. "   " .. ALIGN_MODES[state.align] .. "   " .. mode, sageStyle },
        }, 640, 0, monogramSmall, "left")
        love.graphics.setColor(1, 1, 1, 1)
        header:draw(58, 98)

        local cardX, cardY = 48, 176
        local cardW = state.width
        local cardH = math.max(rendered:height(), font:getHeight())
        love.graphics.setColor(palette.panel)
        love.graphics.rectangle("fill", cardX - 18, cardY - 18, cardW + 36, cardH + 36, 8, 8)
        love.graphics.setColor(palette.guide)
        love.graphics.rectangle("line", cardX - 18, cardY - 18, cardW + 36, cardH + 36, 8, 8)

        local current = state.typewriter and animated(state.time) or rendered

        -- Draw line guides and y positions from RenderedText.lines.
        love.graphics.setLineWidth(1)
        for i, line in ipairs(current.lines) do
            local left = cardX - 10
            if state.align == "center" then
                left = cardX + (state.width - line.width) / 2 - 10
            elseif state.align == "right" then
                left = cardX + state.width - line.width - 10
            elseif state.align == "justify" then
                left = cardX - 10
            end
            local right = state.align == "justify" and (cardX + state.width + 10) or (left + line.width + 20)
            love.graphics.setColor(palette.border)
            love.graphics.line(left, cardY + line.y, right, cardY + line.y)
            love.graphics.setColor(palette.muted)
            love.graphics.print(i .. " y=" .. line.y, cardX + state.width + 26, cardY + line.y)
        end

        love.graphics.setColor(1, 1, 1, 1)
        current:draw(cardX, cardY)

        local stats = lovex.text.render({
            { #rendered.lines .. " lines", sageStyle },
            { "   height " .. rendered:height(), mutedStyle },
            { "   width " .. rendered.width, mutedStyle },
        }, 640, 0, monogramSmall, "left")
        love.graphics.setColor(1, 1, 1, 1)
        stats:draw(cardX, cardY + cardH + 46)

        lovex.gui.render()
    end
end
