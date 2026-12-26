-- Answers where the car is on the road, and how fast a careful driver would go there.

local GAP = 4 -- meters between the points of the road
local CORNERING = 7.2 -- meters per second squared that the car can turn with on gravel
local BRAKING = 5.5
local TOP = 47

local function clamp(value, low, high) return math.max(low, math.min(high, value)) end

function start()
    local points = shared.stage.points
    local count = #points
    local track = {length = (count - 1) * GAP}
    shared.track = track

    -- The position and direction at a distance from the start of the road.
    function track.at(along)
        local value = clamp(along / GAP, 0, count - 1.001)
        local i = math.floor(value)
        local a, b = points[i + 1], points[i + 2]
        return a + (b - a) * (value - i), (b - a):normalized()
    end

    -- How far along the road a position is, and how far to the right of its middle. Only looks near
    -- the last known place, because the road comes close to itself.
    function track.nearest(position, hint)
        local first = clamp(math.floor(hint / GAP) - 9, 0, count - 2)
        local best, along, side = 1e9, hint, 0
        for i = first, math.min(first + 20, count - 2) do
            local a, b = points[i + 1], points[i + 2]
            local dx, dz = b.x - a.x, b.z - a.z
            local px, pz = position.x - a.x, position.z - a.z
            local t = clamp((px * dx + pz * dz) / (dx * dx + dz * dz), 0, 1)
            local ox, oz = px - dx * t, pz - dz * t
            local distance = ox * ox + oz * oz
            if distance < best then
                best, along = distance, (i + t) * GAP
                side = dx * oz - dz * ox > 0 and 1 or -1
            end
        end
        return along, side * math.sqrt(best)
    end

    local speeds = {}
    for i = 1, count do
        local a, b, c = points[math.max(1, i - 3)], points[i], points[math.min(count, i + 3)]
        local before, after = b - a, c - b
        local turn = 0
        if before:length() > 0.1 and after:length() > 0.1 then
            before, after = before:normalized(), after:normalized()
            turn = math.abs(math.atan(before.x * after.z - before.z * after.x, before.x * after.x + before.z * after.z))
        end
        local radius = 3 * GAP / math.max(turn, 0.002)
        -- Slower over crests, where the wheels have no grip.
        local drop = clamp((before.y or 0) - (after.y or 0), 0, 1)
        speeds[i] = math.min(TOP, math.sqrt(CORNERING * radius)) * (1 - clamp(drop - 0.05, 0, 0.15))
    end
    for i = count - 1, 1, -1 do
        speeds[i] = math.min(speeds[i], math.sqrt(speeds[i + 1] ^ 2 + 2 * BRAKING * GAP))
    end
    function track.speed(along)
        return speeds[clamp(math.floor(along / GAP + 1.5), 1, count)]
    end
end
