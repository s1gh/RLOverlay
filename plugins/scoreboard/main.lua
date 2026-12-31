-- Keep the score during goal replays, but never show an empty menu clock.
rl.visibleWhen(function(m)
    return m.mode == "match"
        and m.score ~= nil
        and m.seconds ~= nil
        and m.phase ~= "none"
        and m.phase ~= "lobby"
        and m.phase ~= "ended"
        and m.phase ~= "podium"
end)

local function reset()
    return {
        blue = "0",
        orange = "0",
        clock = { text = "–:––", state = "normal" },
        phase = {
            text = "WAITING",
            state = "normal",
        },
    }
end

rl.on("MatchDestroyed", reset)
rl.on("Disconnected", reset)
rl.on("MatchChanged", function(match)
    local state = match.isOvertime and "overtime" or "normal"
    local view = { phase = { text = match.isOvertime and "OVERTIME" or "MATCH", state = state } }
    if match.seconds then
        local seconds = math.max(0, math.floor(match.seconds))
        view.clock = { text = string.format("%d:%02d", seconds // 60, seconds % 60), state = state }
    end
    if match.score then
        view.blue = { text = match.score.blue, animation = "pop" }
        view.orange = { text = match.score.orange, animation = "pop" }
    end
    return view
end)
