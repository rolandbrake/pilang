-- Repeated calls to different methods on the same instance.
local Worker = {}
Worker.__index = Worker

function Worker:first(value) return value + 1 end
function Worker:second(value) return value + 1 end
function Worker:third(value) return value + 1 end
function Worker:fourth(value) return value + 1 end

local function main()
    local worker = setmetatable({}, Worker)
    local value = 0
    local i = 0
    local t0 = os.clock()
    while i < 250000 do
        value = worker:first(value)
        value = worker:second(value)
        value = worker:third(value)
        value = worker:fourth(value)
        i = i + 1
    end
    print((os.clock() - t0) * 1000)
    assert(value == 1000000, "incorrect method result")
end

main()
