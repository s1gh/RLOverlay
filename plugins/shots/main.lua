local function reset()
    return { left = "0", right = "0", share = { fill = 0 }, track = { fill = 0 } }
end

local function render(shots)
    local sum = shots.blue + shots.orange
    if sum == 0 then
        return reset()
    end
    return {
        share = { fill = shots.blue / sum, smoothMs = 220 },
        track = { fill = 1 },
        left = shots.blue,
        right = shots.orange,
    }
end

rl.on("MatchReset", reset)
rl.on("TeamShotsChanged", render)
