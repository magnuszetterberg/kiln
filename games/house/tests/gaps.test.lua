-- Written by tools/make_scene.py. From the middle of each room, rays go in all directions. A ray may only leave the house
-- through a door, a window, or the hole in the roof. Coordinates are those of tools/plan.py.
local OPENINGS = {
    {5.575, -0.05, -0.03, 6.525, 0.25, 2.105},
    {5.075, 8.35, -0.03, 5.975, 8.65, 2.075},
    {4.65, 2.525, -0.03, 4.85, 3.425, 2.075},
    {3.525, 4.55, -0.03, 4.425, 4.75, 2.075},
    {5.425, 4.55, -0.03, 6.325, 4.75, 2.075},
    {4.65, 6.575, -0.03, 4.85, 7.475, 2.075},
    {7.75, 3.755, -0.03, 7.95, 4.525, 2.045},
    {3.475, 3.55, 2.83, 4.375, 3.75, 4.935},
    {0.595, 4.55, 2.83, 1.495, 4.75, 4.935},
    {3.475, 4.55, 2.83, 4.375, 4.75, 4.935},
    {6.175, 4.55, 2.83, 7.075, 4.75, 4.935},
    {4.835, 1.05, 2.83, 5.585, 1.25, 4.935},
    {0.825, -0.05, 0.695, 1.775, 0.25, 2.195},
    {2.975, -0.05, 0.695, 3.925, 0.25, 2.195},
    {-0.05, 1.925, 0.695, 0.25, 2.875, 2.195},
    {-0.05, 6.425, 0.695, 0.25, 7.375, 2.195},
    {1.975, 8.35, 0.695, 2.925, 8.65, 2.195},
    {6.725, 8.35, 1.055, 7.775, 8.65, 2.205},
    {8.75, 6.425, 1.055, 9.05, 7.275, 2.205},
    {8.025, -0.05, 1.425, 8.675, 0.25, 2.425},
    {8.75, 3.885, 1.395, 9.05, 4.355, 2.045},
    {0.825, -0.05, 3.555, 1.775, 0.25, 5.005},
    {2.975, -0.05, 3.555, 3.925, 0.25, 5.005},
    {-0.05, 1.425, 3.555, 0.25, 2.375, 5.005},
    {6.375, -0.05, 3.555, 7.225, 0.25, 5.005},
    {-0.05, 3.845, 3.685, 0.25, 4.455, 4.935},
    {-0.05, 6.475, 3.555, 0.25, 7.325, 5.005},
    {0.875, 8.35, 3.555, 1.725, 8.65, 5.005},
    {3.425, 8.35, 4.035, 4.075, 8.65, 5.035},
    {5.825, 8.35, 3.555, 6.775, 8.65, 5.005},
    {8.75, 6.025, 3.555, 9.05, 6.975, 5.005},
    {-0.05, 3.975, 6.675, 0.25, 4.625, 7.525},
}
local PLACES = {
    living = {2.4, 2.4, 1.5},
    dining = {2.4, 6.9, 1.5},
    kitchen = {6.4, 6.4, 1.5},
    hall = {6.3, 2.4, 1.5},
    toilet = {8.3, 4.2, 1.5},
    main = {2.6, 2.0, 4.36},
    small = {1.4, 6.0, 4.36},
    bath = {3.9, 6.0, 4.36},
    child = {6.2, 6.2, 4.36},
    landing = {6.8, 3.0, 4.36},
    corridor = {2.0, 4.15, 4.36},
    attic = {5.6, 4.3, 7.2},
}
local RUIN = {7.95, 7.45}

local function leaves_through_an_opening(o, d)
    for _, b in ipairs(OPENINGS) do
        local near, far = 0, 60
        for i = 1, 3 do
            if math.abs(d[i]) < 1e-9 then
                if o[i] < b[i] or o[i] > b[i + 3] then near = 99 end
            else
                local t1, t2 = (b[i] - o[i]) / d[i], (b[i + 3] - o[i]) / d[i]
                near, far = math.max(near, math.min(t1, t2)), math.min(far, math.max(t1, t2))
            end
        end
        if near < far then return true end
    end
    -- The hole in the roof: about a meter around the place where water came in
    for t = 0.5, 6, 0.1 do
        local x, y, z = o[1] + d[1] * t, o[2] + d[2] * t, o[3] + d[3] * t
        if z > 5.4 and math.abs(x - RUIN[1]) < 1.1 and math.abs(y - RUIN[2]) < 1.3 then return true end
    end
    return false
end

function test_no_gap_shows_the_sky()
    step(1)
    local bad = {}
    for name, o in pairs(PLACES) do
        for i = 0, 5999 do
            local up = 1 - 2 * (i + 0.5) / 6000
            local around, flat = i * 2.399963, math.sqrt(1 - up * up)
            local d = {flat * math.cos(around), flat * math.sin(around), up}
            local hit = physics.raycast(vec3(o[1], o[3], -o[2]), vec3(d[1], d[3], -d[2]), 60)
            local out = not hit
            if hit and not out then
                local x, y = hit.point.x, -hit.point.z
                -- The soil below the floorboards is inside of the foundation, so it stays dark
                out = x < -0.05 or x > 9.05 or y < -0.05 or y > 8.65
            end
            if out and not leaves_through_an_opening(o, d) then
                bad[#bad + 1] = string.format("%s toward (%.2f, %.2f, %.2f)", name, d[1], d[2], d[3])
            end
        end
    end
    for i = 1, math.min(#bad, 12) do log(bad[i]) end
    expect(#bad == 0, #bad .. " rays leave the house through gaps")
end
