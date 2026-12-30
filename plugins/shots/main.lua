rl.visibleWhen(function(match)
    return match.phase ~= "none" and match.phase ~= "lobby" and match.phase ~= "replay"
end)

local function reset()
    return {left="0", right="0", share={fill=0}, track={fill=0}}
end

rl.on("MatchDestroyed", reset)
rl.on("Disconnected", reset)
rl.on("StateUpdated", function()
    local totals = {[0]=0, [1]=0}
    for _, player in ipairs(rl.players()) do
        local team = player.team
        if totals[team] then totals[team] = totals[team] + (player.shots or 0) end
    end
    local sum = totals[0] + totals[1]
    if sum == 0 then return reset() end
    return {share={fill=totals[0] / sum}, track={fill=1},
            left=string.format("%d", totals[0]), right=string.format("%d", totals[1])}
end)
