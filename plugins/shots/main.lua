rl.visibleWhen(function(match)
    return match.mode == "match" and match.phase ~= "lobby" and match.phase ~= "replay" and not match.isReplay
end)

local function reset()
    return { left = "0", right = "0", share = { fill = 0 }, track = { fill = 0 } }
end

rl.on("MatchDestroyed", reset)
rl.on("Disconnected", reset)
rl.on("TeamShotsChanged", function(shots)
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
end)
