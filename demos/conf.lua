function love.conf(t)
    t.identity = "love2d-demos"
    t.version = "12.0"
    t.window.title = "LÖVE 12 demos"
    t.window.width = 960
    t.window.height = 540
    t.window.resizable = true
    t.highdpi = true
    t.modules.physics = false
    t.modules.touch = false
    t.modules.video = false
end
