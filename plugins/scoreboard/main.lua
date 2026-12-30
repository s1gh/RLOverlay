local function reset()
    return {blue="0", orange="0", clock="–:––", phase={text="WAITING", state="normal"}}
end

rl.on("MatchDestroyed", reset)
rl.on("Disconnected", reset)
rl.on("StateUpdated", function(match)
    local view = {phase = {text=match.isOvertime and "OVERTIME" or "MATCH",
                           state=match.isOvertime and "overtime" or "normal"}}
    if match.seconds then
        local seconds = math.max(0, math.floor(match.seconds))
        view.clock = string.format("%d:%02d", seconds // 60, seconds % 60)
    end
    if match.score then
        view.blue = string.format("%d", match.score.blue)
        view.orange = string.format("%d", match.score.orange)
    end
    return view
end)
