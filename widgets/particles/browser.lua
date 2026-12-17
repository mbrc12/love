local Browser = {}
Browser.__index = Browser

local IMAGE_EXTENSIONS = {
    png = true,
    jpg = true,
    jpeg = true,
    bmp = true,
    tga = true,
}

local function isImageFile(name)
    local ext = name:match("%.([^%.]+)$")
    return ext ~= nil and IMAGE_EXTENSIONS[ext:lower()] == true
end

local function normalizePath(path)
    if type(path) ~= "string" then
        return nil
    end
    path = path:gsub("\\", "/")
    local parts = {}
    for part in path:gmatch("[^/]+") do
        if part == ".." then
            if #parts == 0 then
                return nil
            end
            table.remove(parts)
        elseif part ~= "." and part ~= "" then
            parts[#parts + 1] = part
        end
    end
    return table.concat(parts, "/")
end

local function parentPath(path)
    if path == "" then
        return ""
    end
    local parent = path:match("^(.*)/[^/]+$")
    return parent or ""
end

function Browser.new()
    return setmetatable({
        open = false,
        dir = "",
        pathInput = "",
        filter = "",
        selected = nil,
        entries = {},
        error = nil,
    }, Browser)
end

function Browser:refresh()
    local ok, items = pcall(love.filesystem.getDirectoryItems, self.dir)
    if not ok then
        self.entries = {}
        self.error = "cannot read directory: " .. tostring(items)
        return
    end

    local entries = {}
    for _, name in ipairs(items) do
        local path = self.dir == "" and name or (self.dir .. "/" .. name)
        local okInfo, info = pcall(love.filesystem.getInfo, path)
        if okInfo and info then
            if info.type == "directory" then
                entries[#entries + 1] = { name = name, path = path, dir = true }
            elseif info.type == "file" and isImageFile(name) then
                entries[#entries + 1] = { name = name, path = path, dir = false }
            end
        end
    end

    table.sort(entries, function(a, b)
        if a.dir ~= b.dir then
            return a.dir
        end
        return a.name:lower() < b.name:lower()
    end)

    self.entries = entries
    self.error = nil
end

function Browser:openAt(path)
    local normalized = normalizePath(path or "")
    if normalized == nil then
        self.error = "path cannot leave the game source"
        return false
    end

    if normalized ~= "" then
        local ok, info = pcall(love.filesystem.getInfo, normalized)
        if not ok or not info or info.type ~= "directory" then
            self.error = "not a directory: " .. normalized
            return false
        end
    end

    self.dir = normalized
    self.pathInput = normalized
    self.selected = nil
    self.filter = ""
    self:refresh()
    return true
end

function Browser:openForConfig(cfg)
    self.open = true
    local dir = ""
    if not cfg.builtin and cfg.texture ~= "" then
        dir = cfg.texture:match("^(.*)/[^/]+$") or ""
    end
    self:openAt(dir)
    if not cfg.builtin and cfg.texture ~= "" and self.dir == (cfg.texture:match("^(.*)/[^/]+$") or "") then
        self.selected = cfg.texture
    end
end

function Browser:goPath()
    local entered = normalizePath(self.pathInput or "")
    if entered == nil then
        self.error = "path cannot leave the game source"
        return
    end

    if entered ~= "" then
        local ok, info = pcall(love.filesystem.getInfo, entered)
        if ok and info and info.type == "file" and isImageFile(entered) then
            local dir = parentPath(entered)
            if self.dir ~= dir then
                self:openAt(dir)
            end
            self.selected = entered
            return
        end
    end

    if not self:openAt(entered) then
        self.pathInput = self.dir
    end
end

function Browser:draw(gui, screenW, screenH)
    if not self.open then
        return nil
    end

    local winW, winH = 660, 480
    local winX = math.max(0, math.floor((screenW - winW) / 2))
    local winY = math.max(0, math.floor((screenH - winH) / 2))

    local visible, open = gui:beginWindow("Select texture##particles_browser", {
        x = winX,
        y = winY,
        width = winW,
        height = winH,
        open = true,
    })

    local chosen = nil
    if open then
        -- Path row.
        if gui:button("Up") then
            self:openAt(parentPath(self.dir))
        end
        gui:sameLine()
        gui:setNextItemWidth(380)
        local changed, text = gui:inputText("##path", self.pathInput)
        if changed then
            self.pathInput = text
        end
        gui:sameLine()
        if gui:button("Go") then
            self:goPath()
        end
        gui:sameLine()
        if gui:button("Refresh") then
            self:refresh()
        end

        gui:setNextItemWidth(240)
        changed, text = gui:inputText("##filter", self.filter)
        if changed then
            self.filter = text
        end
        gui:sameLine()
        if gui:button("Clear filter") then
            self.filter = ""
        end

        if self.error then
            gui:textColored({ 1, 0.42, 0.42, 1 }, self.error)
        end

        local filter = self.filter:lower()
        local visibleEntries = {}
        for _, entry in ipairs(self.entries) do
            if filter == "" or entry.name:lower():find(filter, 1, true) then
                visibleEntries[#visibleEntries + 1] = entry
            end
        end

        local enterPath = nil
        local childVisible = gui:beginChild("##entries", 0, 315, { border = true })
        if childVisible then
            if #visibleEntries == 0 then
                gui:text("No images or folders here.")
            end
            for _, entry in ipairs(visibleEntries) do
                local label = entry.dir and (entry.name .. "/") or entry.name
                local clicked = gui:selectable(label .. "##" .. entry.path, self.selected == entry.path)
                if clicked then
                    if entry.dir then
                        enterPath = entry.path
                    else
                        self.selected = entry.path
                    end
                end
            end
        end
        gui:endChild()

        if enterPath then
            self:openAt(enterPath)
        end

        if self.selected then
            gui:text("Selected: " .. self.selected)
        else
            gui:text("Select a texture image.")
        end

        gui:beginDisabled(self.selected == nil)
        if gui:button("Open") and self.selected then
            chosen = self.selected
            self.open = false
        end
        gui:endDisabled()
        gui:sameLine()
        if gui:button("Cancel") then
            self.open = false
        end
    end

    gui:endWindow()

    if not open then
        self.open = false
    end

    if visible and chosen == nil and self.open == false then
        self.error = nil
    end
    return chosen
end

return Browser
