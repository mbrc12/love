local function near(a, b, eps)
    return math.abs(a - b) <= (eps or 1e-4)
end

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error")
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

local function resetLog(log)
    for i = #log, 1, -1 do
        log[i] = nil
    end
end

local function pixel(canvas, x, y)
    local data = love.graphics.readbackTexture(canvas)
    return data:getPixel(x, y)
end

local W, H = 64, 48
local DEFAULT_FIT = function()
    return { x = 10, y = 20, scale = 2 }
end

local function makeManager(opts)
    opts = opts or {}
    local presents = {}
    local settings = {
        canvas = opts.canvas or { width = W, height = H, filter = "nearest" },
        clear = opts.clear or { 0, 0, 0, 1 },
        fit = opts.fit or DEFAULT_FIT,
    }
    if opts.present ~= false then
        settings.present = opts.present or function(canvas, placement, manager)
            presents[#presents + 1] = {
                canvas = canvas,
                placement = placement,
                manager = manager,
            }
        end
    end
    if opts.useDefaultFit then
        settings.fit = nil
    end
    local manager = lovex.render.newScreenManager(settings)
    return manager, presents
end

local function makeScreen(log, name, opts)
    opts = opts or {}
    local viewport = opts.viewport or lovex.viewport.new(opts.width or W, opts.height or H, {
        cameraMode = opts.cameraMode or "topleft",
    })
    local layer = {
        name = opts.layerName or "screen",
        viewport = viewport,
        clear = opts.clear or { 0.2, 0.3, 0.4, 1 },
        placement = opts.placement or opts.transform,
        composite = opts.composite,
        pointer = opts.pointer,
        blend = opts.blend,
    }
    local drawer = lovex.render.newDraw(opts.layers or { layer })
    local screen = {
        name = name,
        viewport = viewport,
        drawer = drawer,
        entered = 0,
        exited = 0,
        suspended = 0,
        resumed = 0,
        updated = 0,
        drawn = 0,
        commands = 0,
        lastDt = nil,
        lastCanvas = nil,
    }
    screen.enter = function(self)
        self.entered = self.entered + 1
        log[#log + 1] = name .. ".enter"
        if opts.enter then opts.enter(self) end
    end
    screen.exit = function(self)
        self.exited = self.exited + 1
        log[#log + 1] = name .. ".exit"
        if opts.exit then opts.exit(self) end
    end
    screen.suspend = function(self)
        self.suspended = self.suspended + 1
        log[#log + 1] = name .. ".suspend"
        if opts.suspend then opts.suspend(self) end
    end
    screen.resume = function(self)
        self.resumed = self.resumed + 1
        log[#log + 1] = name .. ".resume"
        if opts.resume then opts.resume(self) end
    end
    screen.update = function(self, dt)
        self.updated = self.updated + 1
        self.lastDt = dt
        log[#log + 1] = name .. ".update"
        if opts.update then opts.update(self, dt) end
    end
    screen.draw = function(self, canvas)
        self.drawn = self.drawn + 1
        self.lastCanvas = canvas
        log[#log + 1] = name .. ".draw"
        assert(canvas ~= nil and canvas:getWidth() == W and canvas:getHeight() == H,
            "manager provides game-resolution canvas")
        if opts.draw then opts.draw(self, canvas) end
        self.drawer:begin(canvas)
        self.drawer:add(opts.layerName or "screen", opts.z or 0, function()
            self.commands = self.commands + 1
            log[#log + 1] = name .. ".cmd"
            if opts.command then
                opts.command(self)
            else
                love.graphics.setColor(opts.color or { 0.25, 0.5, 0.75, 1 })
                if type(opts.color) == "table" then
                    love.graphics.setColor(opts.color[1], opts.color[2], opts.color[3], opts.color[4] or 1)
                end
                love.graphics.rectangle("fill", 0, 0, W, H)
            end
        end)
        self.drawer:finish()
    end
    return screen
end

local function makeTransition(log, name, duration, opts)
    opts = opts or {}
    local tr = { duration = duration }
    tr.start = function(self, ctx)
        self.startCalled = true
        self.startOperation = ctx.operation
        self.startFrom = ctx.from
        self.startTo = ctx.to
        log[#log + 1] = name .. ".start"
        if opts.start then opts.start(self, ctx) end
    end
    tr.update = function(self, dt, ctx)
        self.updateCount = (self.updateCount or 0) + 1
        self.lastDt = dt
        self.updateProgress = ctx.progress
        log[#log + 1] = name .. ".update"
        if opts.update then opts.update(self, dt, ctx) end
    end
    tr.finish = function(self, ctx)
        self.finishCount = (self.finishCount or 0) + 1
        self.finishProgress = ctx.progress
        self.finishInterrupted = ctx.interrupted
        log[#log + 1] = name .. ".finish"
        if opts.finish then opts.finish(self, ctx) end
    end
    tr.draw = function(self, ctx)
        self.drawCount = (self.drawCount or 0) + 1
        self.ctx = ctx
        self.operation = ctx.operation
        self.width = ctx.width
        self.height = ctx.height
        self.progress = ctx.progress
        self.to = ctx.to
        self.from = ctx.from
        log[#log + 1] = name .. ".draw"
        if opts.draw then
            opts.draw(self, ctx)
        else
            local from = ctx:drawFrom()
            local to = ctx:drawTo()
            local from2 = ctx:drawFrom()
            local to2 = ctx:drawTo()
            self.fromCanvas = from
            self.toCanvas = to
            if from2 ~= nil then assert(from2:getWidth() == W) end
            if to2 ~= nil then assert(to2:getWidth() == W) end
            if from then
                assert(from:getWidth() == W and from:getHeight() == H)
            end
            if to then
                assert(to:getWidth() == W and to:getHeight() == H)
            end
            love.graphics.setColor(0.25, 0.5, 0.75, 1)
            love.graphics.rectangle("fill", 0, 0, ctx.width, ctx.height)
            love.graphics.setColor(1, 1, 1, 1)
        end
    end
    return tr
end

function love.load()
    assert(type(lovex.render.newScreenManager) == "function")

    -- Configuration validation.
    expectError(function() lovex.render.newScreenManager() end, "settings must be a table")
    expectError(function() lovex.render.newScreenManager({}) end, "canvas must be a table")
    expectError(function() lovex.render.newScreenManager({ canvas = {} }) end, "width and canvas.height")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 0, height = 10 } }) end, "width")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10, nope = 1 } }) end, "unknown canvas field")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10, format = "nope" } }) end, "unknown canvas format")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10, filter = "nope" } }) end, "unknown canvas filter")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10, wrap = "nope" } }) end, "unknown canvas wrap")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10 }, nope = 1 }) end, "unknown manager setting")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10 }, clear = "nope" }) end, "clear must be")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10 }, fit = 5 }) end, "fit must be")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10 }, fit = { nope = true } }) end, "unknown fit option")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10 }, fit = { integer = 1 } }) end, "integer must be a boolean")
    expectError(function() lovex.render.newScreenManager({ canvas = { width = 10, height = 10 }, present = 1 }) end, "present must be a function")

    local manager, presents = makeManager()
    assert(manager:getSize() == 0 and manager:isEmpty() and manager:getCurrent() == nil)
    assert(manager:getCanvas():getWidth() == W and manager:getCanvas():getHeight() == H)
    assert(manager:pop() == nil)
    assert(not manager:isTransitioning())
    assert(manager:finishTransition() == false)

    local log = {}

    -- Screen validation (layers are Draw's concern, not the manager's).
    expectError(function() manager:push("nope") end, "table")
    expectError(function() manager:push(makeScreen({}, "u"), { nope = true }) end, "unknown screen option")

    -- Normal rendering, manager-cleared composite and declarative draw calls.
    local A = makeScreen(log, "A", {
        clear = { 0.2, 0.3, 0.4, 1 },
        command = function()
            love.graphics.setColor(1, 0, 0, 1)
            love.graphics.rectangle("fill", 0, 0, 8, 8)
        end,
    })
    manager:push(A)
    assert(manager:getCurrent() == A and manager:getSize() == 1)
    assert(A.entered == 1)
    manager:update(0.25)
    assert(A.updated == 1 and A.lastDt == 0.25)
    manager:draw()
    assert(A.drawn == 1 and A.commands == 1)
    assert(A.lastCanvas == manager:getCanvas())
    assert(not A.drawer:isActive())
    assert(#presents == 1)
    assert(presents[1].canvas == manager:getCanvas())
    assert(presents[1].manager == manager)
    assert(presents[1].placement.x == 10 and presents[1].placement.y == 20 and presents[1].placement.scale == 2)
    local r, g, b, a = pixel(manager:getCanvas(), 4, 4)
    assert(near(r, 1) and near(g, 0) and near(b, 0), "screen command rendered")
    r, g, b, a = pixel(manager:getCanvas(), 20, 20)
    assert(near(r, 0.2, 0.01) and near(g, 0.3, 0.01) and near(b, 0.4, 0.01), "layer clear color rendered")

    -- Immediate lifecycle and top-only update/draw.
    local B = makeScreen(log, "B")
    resetLog(log)
    assert(manager:push(B) == B)
    assert(table.concat(log, ",") == "A.suspend,B.enter")
    assert(A.suspended == 1)
    resetLog(log)
    manager:update(0.1)
    assert(table.concat(log, ",") == "B.update")
    assert(A.updated == 1 and B.updated == 1)
    resetLog(log)
    manager:draw()
    assert(table.concat(log, ",") == "B.draw,B.cmd")

    resetLog(log)
    local removed = manager:pop()
    assert(removed == B and manager:getCurrent() == A)
    assert(table.concat(log, ",") == "B.exit,A.resume")

    -- Fresh manager for precise lifecycle order.
    local mgr2, presents2 = makeManager()
    local LA, LB, LC, LD, LE = {}, {}, {}, {}, {}
    local S_A = makeScreen(LA, "A")
    local S_B = makeScreen(LB, "B")
    local S_C = makeScreen(LC, "C")
    local S_D = makeScreen(LD, "D")
    local S_E = makeScreen(LE, "E")
    assert(mgr2:push(S_A) == S_A)
    assert(LA[1] == "A.enter")
    resetLog(LA); resetLog(LB)
    assert(mgr2:push(S_B) == S_B)
    assert(table.concat(LA, ",") == "A.suspend")
    assert(table.concat(LB, ",") == "B.enter")
    resetLog(LA); resetLog(LB)
    mgr2:update(0.25); mgr2:draw()
    assert(table.concat(LB, ",") == "B.update,B.draw,B.cmd")
    assert(table.concat(LA, ",") == "", "only top screen updates/draws")
    resetLog(LA); resetLog(LB)
    local popped = mgr2:pop()
    assert(popped == S_B and mgr2:getCurrent() == S_A)
    assert(table.concat(LB, ",") == "B.exit")
    assert(table.concat(LA, ",") == "A.resume")

    resetLog(LA)
    assert(mgr2:replace(S_C) == S_C)
    assert(table.concat(LA, ",") == "A.exit" and LC[1] == "C.enter")
    resetLog(LC); resetLog(LD)
    mgr2:push(S_D)
    resetLog(LC); resetLog(LD); resetLog(LE)
    assert(mgr2:switch(S_E) == S_E)
    assert(table.concat(LD, ",") == "D.exit" and table.concat(LC, ",") == "C.exit" and LE[1] == "E.enter")

    -- Screen draw hook does not define layers inline.
    local oneScreen = makeScreen({}, "one")
    assert(type(oneScreen.drawer.layers) == "table")
    mgr2:switch(oneScreen)

    -- Manager also works without Draw: a screen may draw directly into the canvas.
    local raw = {}
    raw.draw = function(self, canvas)
        love.graphics.setCanvas(canvas)
        love.graphics.clear(0.1, 0.2, 0.3, 1)
        love.graphics.setCanvas()
        raw.drawn = (raw.drawn or 0) + 1
    end
    local mgrRaw = makeManager({ present = false })
    mgrRaw:push(raw)
    mgrRaw:draw()
    assert(raw.drawn == 1)
    local rr, rg, rb = pixel(mgrRaw:getCanvas(), 2, 2)
    assert(near(rr, 0.1, 0.01) and near(rg, 0.2, 0.01) and near(rb, 0.3, 0.01))

    -- Transitions: switch from S1 to B.
    local mgr3, presents3 = makeManager()
    local LL = {}
    local S1 = makeScreen(LL, "S1", { clear = { 0.5, 0.5, 0.5, 1 } })
    local TB = makeScreen(LL, "TB", { clear = { 0.1, 0.1, 0.1, 1 } })
    mgr3:push(S1)
    mgr3:update(0)
    mgr3:draw()
    assert(S1.drawn == 1)
    local s1UpdatesBefore = S1.updated
    resetLog(LL)
    local tr = makeTransition(LL, "T", 0.4)
    local start = mgr3:switch(TB, { transition = tr })
    assert(start == TB)
    assert(mgr3:isTransitioning() and mgr3:getCurrent() == TB)
    assert(TB.entered == 1 and S1.exited == 0)
    assert(table.concat(LL, ",") == "TB.enter,T.start")
    assert(TB.drawn == 0, "incoming screen is not drawn until transition draw")
    assert(tr.startOperation == "switch")
    assert(#tr.startFrom == 1 and tr.startFrom[1] == S1)
    assert(#tr.startTo == 1 and tr.startTo[1] == TB)

    resetLog(LL)
    mgr3:update(0.1)
    assert(table.concat(LL, ",") == "T.update")
    assert(S1.updated == s1UpdatesBefore and TB.updated == 0)
    assert(tr.lastDt == 0.1 and near(tr.updateProgress, 0.25))

    resetLog(LL)
    mgr3:draw()
    assert(table.concat(LL, ",") == "T.draw,S1.draw,S1.cmd,TB.draw,TB.cmd")
    assert(S1.drawn == 2 and TB.drawn == 1)
    assert(tr.fromCanvas:getWidth() == W and tr.toCanvas:getHeight() == H)
    assert(tr.width == W and tr.height == H and tr.operation == "switch")
    assert(#presents3 == 2 and presents3[2].canvas == mgr3:getCanvas())
    local pr, pg, pb = pixel(mgr3:getCanvas(), 10, 10)
    assert(near(pr, 0.25, 0.01) and near(pg, 0.5, 0.01) and near(pb, 0.75, 0.01), "transition draws into manager main canvas")
    -- Frames are cached; calling drawFrom/drawTo again in the same transition does not redraw screens.
    resetLog(LL)
    mgr3:draw()
    assert(table.concat(LL, ",") == "T.draw")
    assert(S1.drawn == 2 and TB.drawn == 1)
    -- Context methods are only available during transition draw.
    expectError(function() tr.ctx:drawFrom() end, "Transition:draw")
    expectError(function() tr.ctx:drawTo() end, "Transition:draw")

    -- Completion: finish, then deferred exit; completion update does not update screens.
    resetLog(LL)
    mgr3:update(0.3)
    assert(table.concat(LL, ",") == "T.update,T.finish,S1.exit")
    assert(tr.finishCount == 1 and tr.finishProgress == 1 and tr.finishInterrupted == false)
    assert(S1.exited == 1 and not mgr3:isTransitioning() and mgr3:getCurrent() == TB)
    assert(TB.updated == 0)
    resetLog(LL)
    mgr3:update(0.05)
    assert(table.concat(LL, ",") == "TB.update")
    assert(TB.updated == 1)

    -- Initial transition (from empty) and push/pop transitions.
    local mgrInit, presentsInit = makeManager()
    local LI = {}
    local S0 = makeScreen(LI, "S0")
    local initTr = makeTransition(LI, "IT", 0.2)
    mgrInit:switch(S0, { transition = initTr })
    resetLog(LI)
    mgrInit:draw()
    assert(table.concat(LI, ",") == "IT.draw,S0.draw,S0.cmd")
    assert(initTr.fromCanvas == nil and initTr.toCanvas:getWidth() == W)
    mgrInit:update(0.2)
    assert(not mgrInit:isTransitioning())

    local pushTr = makeTransition(LI, "PT", 0.2)
    local P = makeScreen(LI, "P")
    resetLog(LI)
    mgrInit:push(P, { transition = pushTr })
    assert(table.concat(LI, ",") == "P.enter,PT.start")
    resetLog(LI)
    mgrInit:draw()
    assert(table.concat(LI, ",") == "PT.draw,S0.draw,S0.cmd,P.draw,P.cmd")
    resetLog(LI)
    mgrInit:update(0.2)
    assert(table.concat(LI, ",") == "PT.update,PT.finish,S0.suspend")
    assert(mgrInit:getSize() == 2 and mgrInit:getCurrent() == P)

    local popTr = makeTransition(LI, "POP", 0.2)
    resetLog(LI)
    local poppedTransition = mgrInit:pop({ transition = popTr })
    assert(poppedTransition == P and mgrInit:getCurrent() == S0)
    assert(table.concat(LI, ",") == "S0.resume,POP.start")
    assert(P.exited == 0)
    resetLog(LI)
    mgrInit:draw()
    assert(table.concat(LI, ",") == "POP.draw,P.draw,P.cmd,S0.draw,S0.cmd")
    resetLog(LI)
    mgrInit:update(0.2)
    assert(table.concat(LI, ",") == "POP.update,POP.finish,P.exit")
    assert(P.exited == 1)

    -- Switch from a multi-screen stack renders only each stack top.
    local mgrMulti, _ = makeManager()
    local LM = {}
    local L1 = makeScreen(LM, "L1")
    local L2 = makeScreen(LM, "L2")
    local L3 = makeScreen(LM, "L3")
    mgrMulti:switch(L1)
    mgrMulti:push(L2)
    mgrMulti:draw()
    local l1Draws, l2Draws = L1.drawn, L2.drawn
    resetLog(LM)
    local swTr = makeTransition(LM, "SW", 0.2)
    mgrMulti:switch(L3, { transition = swTr })
    resetLog(LM)
    mgrMulti:draw()
    assert(table.concat(LM, ",") == "SW.draw,L2.draw,L2.cmd,L3.draw,L3.cmd")
    assert(L1.drawn == l1Draws and L2.drawn == l2Draws + 1)
    resetLog(LM)
    mgrMulti:finishTransition()
    assert(table.concat(LM, ",") == "SW.finish,L2.exit,L1.exit")
    assert(swTr.finishInterrupted == true)
    assert(mgrMulti:getCurrent() == L3 and mgrMulti:getSize() == 1)

    -- Pop with transition to an empty stack: drawTo returns nil.
    local mgrEmpty = makeManager()
    local LE2 = {}
    local Only = makeScreen(LE2, "Only")
    mgrEmpty:switch(Only)
    local emptyTr = makeTransition(LE2, "ET", 0.2, {
        draw = function(self, ctx)
            local to = ctx:drawTo()
            assert(to == nil, "drawTo returns nil for an empty target stack")
            local from = ctx:drawFrom()
            assert(from ~= nil, "drawFrom still renders the outgoing screen")
            love.graphics.setColor(0, 0, 0, 1)
            love.graphics.rectangle("fill", 0, 0, ctx.width, ctx.height)
        end,
    })
    mgrEmpty:pop({ transition = emptyTr })
    resetLog(LE2)
    mgrEmpty:draw()
    assert(table.concat(LE2, ",") == "ET.draw,Only.draw,Only.cmd")
    mgrEmpty:update(0.2)
    assert(mgrEmpty:isEmpty() and table.concat(LE2, ","):find("Only.exit", 1, true))

    -- Interruption completes the active transition first.
    local mgrInt, _ = makeManager()
    local LInt = {}
    local IA = makeScreen(LInt, "IA")
    local IB = makeScreen(LInt, "IB")
    local IC = makeScreen(LInt, "IC")
    mgrInt:switch(IA)
    local firstTr = makeTransition(LInt, "F1", 0.5)
    local secondTr = makeTransition(LInt, "F2", 0.5)
    resetLog(LInt)
    mgrInt:switch(IB, { transition = firstTr })
    mgrInt:draw()
    resetLog(LInt)
    mgrInt:switch(IC, { transition = secondTr })
    assert(table.concat(LInt, ",") == "F1.finish,IA.exit,IC.enter,F2.start")
    assert(firstTr.finishInterrupted == true)
    assert(mgrInt:isTransitioning() and mgrInt:getCurrent() == IC)
    resetLog(LInt)
    assert(mgrInt:finishTransition() == true)
    assert(table.concat(LInt, ",") == "F2.finish,IB.exit")
    assert(secondTr.finishInterrupted == true)

    -- Presentation placement custom fit and present callback.
    local fitCalls = {}
    local mgrFit, presentsFit = makeManager({
        fit = function(cw, ch, ww, wh)
            fitCalls[#fitCalls + 1] = { cw, ch, ww, wh }
            return { x = 10, y = 20, scale = 2 }
        end,
    })
    local LF = {}
    local FS = makeScreen(LF, "FS")
    mgrFit:push(FS)
    mgrFit:draw()
    assert(#fitCalls >= 1 and fitCalls[1][1] == W and fitCalls[1][2] == H)
    assert(#presentsFit == 1 and presentsFit[1].placement.x == 10 and presentsFit[1].placement.y == 20
        and presentsFit[1].placement.scale == 2 and presentsFit[1].placement.width == W * 2
        and presentsFit[1].placement.height == H * 2)

    -- Invalid custom fit result errors; default fit is usable.
    local mgrBadFit = makeManager({ fit = function() return { x = 0 } end })
    expectError(function() mgrBadFit:getPointerTransform() end, "placement")
    local mgrDefault, presentsDefault = makeManager({ present = false, useDefaultFit = true })
    mgrDefault:push(makeScreen({}, "DS"))
    mgrDefault:draw()
    assert(#presentsDefault == 0)
    assert(#presentsFit >= 1)

    -- Two-stage pointer composition helper.
    local cameraViewport = lovex.viewport.new(W, H, { cameraMode = "topleft" })
    cameraViewport:getCamera():setPosition(10, 20)
    cameraViewport:getCamera():setZoom(2)
    local placement = love.math.newTransform(3, 4, 0, 1, 1)
    local pointerScreen = makeScreen({}, "Pointer", {
        viewport = cameraViewport,
        placement = placement,
        pointer = true,
        layers = {
            { name = "screen", viewport = cameraViewport, clear = { 0, 0, 0, 0 }, placement = placement, pointer = true },
        },
    })
    local mgrPointer = makeManager({ fit = DEFAULT_FIT })
    mgrPointer:push(pointerScreen)
    mgrPointer:draw()

    -- Manager-only: screen -> canvas.
    local managerOnly = lovex.render.updatePointerTransform(lovex.input, mgrPointer, nil)
    assert(managerOnly ~= nil)
    local mcx, mcy = managerOnly:transformPoint(10 + 2 * 30, 20 + 2 * 20)
    assert(near(mcx, 30) and near(mcy, 20), "manager-only pointer mapping")

    -- Draw-only: composite canvas -> world.
    local drawOnly = lovex.render.updatePointerTransform(lovex.input, nil, pointerScreen.drawer)
    assert(drawOnly ~= nil)
    local worldX, worldY = 12, 23
    local vpPoint = cameraViewport:getCamera():worldToViewport(worldX, worldY)
    local drawX, drawY = placement:transformPoint(vpPoint.x, vpPoint.y)
    local dgotX, dgotY = drawOnly:transformPoint(drawX, drawY)
    assert(near(dgotX, worldX) and near(dgotY, worldY), "draw-only pointer mapping")

    -- Both stages: screen -> canvas -> viewport -> world.
    local full = lovex.render.updatePointerTransform(lovex.input, mgrPointer, pointerScreen.drawer)
    local screenX = 10 + 2 * drawX
    local screenY = 20 + 2 * drawY
    local gotX, gotY = full:transformPoint(screenX, screenY)
    assert(near(gotX, worldX) and near(gotY, worldY), "full pointer chain inversion")
    local ix, iy = lovex.input.getPointerTransform():transformPoint(screenX, screenY)
    assert(near(ix, worldX) and near(iy, worldY))

    -- No stage clears the input transform.
    local cleared = lovex.render.updatePointerTransform(lovex.input, nil, nil)
    assert(cleared == nil and lovex.input.getPointerTransform() == nil)
    expectError(function() lovex.render.updatePointerTransform("nope", nil, nil) end, "input must be")
    expectError(function() lovex.render.updatePointerTransform(lovex.input, "nope", nil) end, "ScreenManager expected")
    expectError(function() lovex.render.updatePointerTransform(lovex.input, nil, "nope") end, "Draw expected")

    -- Transitions do not require or update pointer mapping in the manager.
    mgrPointer:update(0)
    lovex.render.updatePointerTransform(lovex.input, mgrPointer, pointerScreen.drawer)
    local beforeTransition = lovex.input.getPointerTransform()
    local ptrTr = makeTransition({}, "PTr", 0.5)
    mgrPointer:switch(pointerScreen, { transition = ptrTr })
    mgrPointer:update(0.01)
    mgrPointer:draw()
    local afterTransition = lovex.input.getPointerTransform()
    assert(afterTransition:transformPoint(screenX, screenY) == beforeTransition:transformPoint(screenX, screenY))

    print("LOVEX_RENDER_SCREEN_TEST_OK")
    love.event.quit()
end
