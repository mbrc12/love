local json = lovex.json
local null = json.null

local function expectError(fn, needle)
    local ok, err = pcall(fn)
    assert(not ok, "expected an error")
    if needle then
        assert(tostring(err):find(needle, 1, true), ("wrong error: %s"):format(tostring(err)))
    end
end

function love.load()
    assert(type(null) == "userdata" and tostring(null) == "null")
    assert(json.encode(nil) == "null")
    assert(json.encode(null) == "null")
    assert(json.encode(true) == "true")
    assert(json.encode(false) == "false")
    assert(json.encode(123) == "123")
    assert(json.encode(-45) == "-45")
    assert(json.encode(1.5) == "1.5")
    assert(json.encode(1.0) == "1.0")
    assert(json.encode("a\"b\\c\n\t") == '"a\\"b\\\\c\\n\\t"')

    assert(json.encode({}) == "{}")
    assert(json.encode(json.object({})) == "{}")
    assert(json.encode(json.array({})) == "[]")
    assert(json.encode({ 1, 2, 3 }) == "[1,2,3]")
    assert(json.encode({ b = 2, a = 1 }) == '{"a":1,"b":2}')
    local unsorted = json.decode(json.encode({ a = 1, b = { 2, 3 } }, { sortKeys = false }))
    assert(unsorted.a == 1 and unsorted.b[2] == 3)
    assert(json.encode(json.array({ 1, 2 })) == "[1,2]")
    assert(json.encode({ 1, null, 3 }) == "[1,null,3]")

    local pretty = json.encode({ a = 1, b = { 2, 3 } }, { pretty = true, indent = 2 })
    assert(pretty:find("\n  \"a\": 1", 1, true), pretty)
    assert(pretty:find("\n  \"b\": [", 1, true), pretty)

    -- Decode primitives, arrays, objects, escapes and null sentinel.
    assert(json.decode("true") == true)
    assert(json.decode("false") == false)
    assert(json.decode('"hello"') == "hello")
    assert(json.decode("null") == null)
    assert(json.decode("1") == 1 and math.type(json.decode("1")) == "integer")
    assert(json.decode("1.0") == 1.0 and math.type(json.decode("1.0")) == "float")
    assert(json.decode("9007199254740993") == 9007199254740993)
    assert(json.decode("9223372036854775808") == 9223372036854775808.0)

    local decoded = json.decode('{"a":1,"b":[true,null,"x"],"c":{"d":2.5}}')
    assert(decoded.a == 1)
    assert(decoded.b[1] == true and decoded.b[2] == null and decoded.b[3] == "x")
    assert(decoded.c.d == 2.5)

    local escapes = json.decode('"a\\nb\\u00e9\\ud83d\\ude00"')
    assert(escapes == "a\nb\195\169\240\159\152\128")

    local decodedArray = json.decode("[]")
    assert(type(decodedArray) == "table" and #decodedArray == 0)
    assert(json.encode(decodedArray) == "[]")
    local decodedObject = json.decode("{}")
    assert(type(decodedObject) == "table" and #decodedObject == 0)
    assert(json.encode(decodedObject) == "{}")

    local roundtrip = {
        name = "demo",
        values = { 1, 2.5, null, false },
        nested = { answer = 42 },
    }
    local encoded = json.encode(roundtrip)
    local again = json.decode(encoded)
    assert(again.name == "demo")
    assert(again.values[1] == 1 and again.values[2] == 2.5 and again.values[3] == null and again.values[4] == false)
    assert(again.nested.answer == 42)

    -- Invalid input and values.
    expectError(function() json.decode("{bad") end, "parse error")
    expectError(function() json.decode("1 x") end, "parse error")
    expectError(function() json.decode('"\\ud800"') end, "parse error")
    expectError(function() json.decode('"\\u00"') end, "parse error")
    expectError(function() json.encode(0 / 0) end, "non-finite")
    expectError(function() json.encode(1 / 0) end, "non-finite")
    expectError(function() json.encode(function() end) end, "function")
    expectError(function() json.encode(lovex.math.Vec2(1, 2)) end, "userdata")
    expectError(function() json.encode("\255") end, "UTF-8")
    expectError(function() json.encode("\193\128") end, "UTF-8")
    expectError(function() json.encode({ "\255" }) end, "UTF-8")
    expectError(function() json.encode({ [1] = 1, a = 2 }) end, "mix")
    expectError(function() json.encode({ [1] = 1, [3] = 3 }) end, "contiguous")
    expectError(function() json.encode({ [1.5] = 2 }) end, "indices")
    expectError(function() json.encode({ [true] = 2 }) end, "keys")
    expectError(function() json.encode({}, { nope = true }) end, "unknown")
    expectError(function() json.encode({}, { pretty = 1 }) end, "pretty")
    expectError(function() json.encode({}, { indent = -1 }) end, "indent")
    expectError(function() json.encode({}, { indent = 2.5 }) end, "indent")
    local cyclic = {}
    cyclic.self = cyclic
    expectError(function() json.encode(cyclic) end, "cyclic")
    local deep = {}
    local cursor = deep
    for _ = 1, 600 do
        cursor.next = {}
        cursor = cursor.next
    end
    expectError(function() json.encode(deep) end, "deep")
    local deepest = string.rep("[", 512) .. string.rep("]", 512)
    local deepestValue = json.decode(deepest)
    assert(json.encode(deepestValue) == deepest)
    expectError(function() json.decode(string.rep("[", 600) .. string.rep("]", 600)) end, "deep")

    -- File helpers use love.filesystem.
    local path = "lovex-json-test.json"
    assert(json.write(path, { ok = true, items = { 1, 2, 3 } }) == true)
    local loaded = json.read(path)
    assert(loaded.ok == true and loaded.items[2] == 2)
    love.filesystem.remove(path)
    expectError(function() json.read(path) end)
    expectError(function() json.write("", {}) end)
    expectError(function() json.read("/not/a/file.json") end)

    print("LOVEX_JSON_TEST_OK")
    love.event.quit()
end
