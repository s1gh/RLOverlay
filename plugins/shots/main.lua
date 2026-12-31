local replayTotals

local function reset()
    replayTotals = nil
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

rl.on("MatchDestroyed", reset)
rl.on("Disconnected", reset)
rl.on("TeamShotsChanged", function(shots)
    local match = rl.match()
    if match.phase == "replay" or match.isReplay then
        replayTotals = shots
        return
    end
    replayTotals = nil
    return render(shots)
end)

-- The first live snapshot always delivers OpponentsChanged after shot updates.
-- If no new totals arrived, the live totals equal the last replay snapshot.
rl.on("OpponentsChanged", function()
    if replayTotals then
        local shots = replayTotals
        replayTotals = nil
        return render(shots)
    end
end)
