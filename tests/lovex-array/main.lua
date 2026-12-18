local array = lovex.array
local Vec2 = lovex.math.Vec2
local Vec3 = lovex.math.Vec3
local Vec4 = lovex.math.Vec4

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error")
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

function love.load()
    -- Int32 arrays.
    local ints = array.newIntArray(4)
    assert(#ints == 4 and ints:getLength() == 4)
    assert(tostring(ints) == "IntArray(4)")
    for i = 1, 4 do assert(ints[i] == 0) end
    ints[1] = 7
    ints[4] = -12
    assert(ints[1] == 7 and ints[4] == -12)
    assert(ints:fill(5) == ints)
    assert(ints[1] == 5 and ints[4] == 5)
    assert(ints:resize(6, 9) == ints)
    assert(#ints == 6 and ints[5] == 9 and ints[6] == 9)
    assert(ints:resize(2) == ints)
    assert(#ints == 2 and ints[1] == 5 and ints[2] == 5)
    assert(ints:clear() == ints and #ints == 0 and ints:getLength() == 0)

    local fromTable = array.newIntArray({ 3, 4, 5 })
    assert(#fromTable == 3 and fromTable[2] == 4)
    local copied = fromTable:copy()
    assert(copied ~= fromTable and #copied == 3 and copied[3] == 5)
    copied[1] = 99
    assert(fromTable[1] == 3)
    local t = fromTable:toTable()
    assert(type(t) == "table" and #t == 3 and t[1] == 3 and t[3] == 5)

    ints = array.newIntArray(3, 42)
    assert(ints[1] == 42 and ints[3] == 42)
    expectError(function() return array.newIntArray()[1] end, "range")
    ints[1] = 2147483647
    assert(ints[1] == 2147483647)
    expectError(function() ints[1] = math.maxinteger end, "range")
    expectError(function() ints[1] = math.mininteger end, "range")
    expectError(function() ints[1] = 1.5 end, "integer")
    expectError(function() return ints[0] end, "range")
    expectError(function() return ints[4] end, "range")
    expectError(function() ints[4] = 1 end, "range")
    expectError(function() return ints[1.5] end, "integer")
    expectError(function() ints[1] = nil end, "expected")
    expectError(function() array.newIntArray(-1) end, "negative")
    expectError(function() array.newIntArray({ 1, nil, 3 }) end)
    expectError(function() array.newIntArray({ 1, 2, extra = 3 }) end)
    expectError(function() array.newIntArray({ [2] = 1 }) end)

    -- Int64 arrays preserve full Lua integer values.
    local int64 = array.newInt64Array({ math.mininteger, -1, 0, 1, math.maxinteger })
    assert(#int64 == 5 and int64[1] == math.mininteger and int64[5] == math.maxinteger)
    int64[3] = 0x123456789abcdef
    assert(int64[3] == 0x123456789abcdef)
    expectError(function() int64[1] = 1.5 end, "integer")

    -- Float64 arrays accept every Lua number.
    local floats = array.newFloat64Array(3, 1.5)
    assert(floats[1] == 1.5 and floats[3] == 1.5)
    floats[2] = 2
    assert(floats[2] == 2.0 and math.type(floats[2]) == "float")
    floats[1] = 0 / 0
    assert(floats[1] ~= floats[1])
    expectError(function() floats[1] = "1" end, "number")

    -- Bool arrays are strict and work across word boundaries.
    local bools = array.newBoolArray(130)
    assert(#bools == 130 and bools[1] == false and bools[130] == false)
    for _, i in ipairs({ 1, 63, 64, 65, 127, 128, 129, 130 }) do
        bools[i] = true
    end
    for _, i in ipairs({ 1, 63, 64, 65, 127, 128, 129, 130 }) do
        assert(bools[i] == true, ("bool at %d"):format(i))
    end
    assert(bools[62] == false and bools[66] == false and bools[126] == false)
    bools:resize(64)
    assert(#bools == 64 and bools[64] == true)
    bools:resize(70, true)
    assert(#bools == 70 and bools[65] == true and bools[70] == true)
    bools:fill(false)
    assert(bools[64] == false and bools[70] == false)
    assert(bools:resize(66, true) == bools and bools[65] == false and bools[66] == false)
    assert(bools:resize(70, true) == bools and bools[67] == true and bools[70] == true and bools[66] == false)
    bools:clear()
    assert(#bools == 0)
    local fromBools = array.newBoolArray({ true, false, true })
    assert(#fromBools == 3 and fromBools[1] and not fromBools[2] and fromBools[3])
    expectError(function() bools[1] = true end, "range")
    bools:resize(1)
    expectError(function() bools[1] = 1 end, "boolean")
    expectError(function() bools[1] = nil end, "boolean")
    expectError(function() array.newBoolArray({ true, 1, false }) end, "boolean")

    -- Vector arrays return snapshots and accept the matching vector type.
    local vec2s = array.newVec2Array(2, Vec2(1, 2))
    assert(#vec2s == 2)
    local snapshot = vec2s[1]
    assert(snapshot.x == 1 and snapshot.y == 2)
    snapshot.x = 99
    assert(vec2s[1].x == 1)
    vec2s[1] = snapshot
    assert(vec2s[1].x == 99)
    vec2s[2] = Vec2(3, 4)
    local table2 = vec2s:toTable()
    assert(type(table2[1]) == "userdata" and table2[1].x == 99 and table2[2].y == 4)
    expectError(function() vec2s[1] = Vec3(1, 2, 3) end, "Vec2")
    expectError(function() vec2s[1] = { x = 1, y = 2 } end, "Vec2")
    expectError(function() array.newVec2Array(1, Vec3(1, 2, 3)) end, "Vec2")

    local vec3s = array.newVec3Array({ Vec3(1, 2, 3), Vec3(4, 5, 6) })
    assert(vec3s[2].x == 4 and vec3s[2].y == 5 and vec3s[2].z == 6)
    local vec4s = array.newVec4Array(1)
    assert(vec4s[1].x == 0 and vec4s[1].w == 0)
    vec4s[1] = Vec4(1, 2, 3, 4)
    assert(vec4s[1].w == 4)
    expectError(function() vec4s[1] = Vec3(1, 2, 3) end, "Vec4")

    -- Array methods are reachable, unknown method names return nil.
    assert(ints.resize ~= nil and ints.getLength ~= nil and ints.toTable ~= nil)
    assert(ints.nope == nil)
    local vecEmpty = array.newVec2Array()
    expectError(function() vecEmpty[1] = Vec2(1, 2) end, "range")

    print("LOVEX_ARRAY_TEST_OK")
    love.event.quit()
end
