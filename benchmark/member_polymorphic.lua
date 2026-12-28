-- Field access at one instruction site across two classes.
local First = {}
First.__index = First
local Second = {}
Second.__index = Second

local function read_value(object)
    return object.value
end

local function main()
    local first = setmetatable({value = 1}, First)
    local second = setmetatable({value = 2}, Second)
    local total = 0
    local i = 0
    local t0 = os.clock()
    while i < 500000 do
        total = total + read_value(first)
        total = total + read_value(second)
        i = i + 1
    end
    print((os.clock() - t0) * 1000)
    assert(total == 1500000, "incorrect field result")
end

main()
