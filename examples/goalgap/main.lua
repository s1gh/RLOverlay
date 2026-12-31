rl.visibleWhen(function(match)
    return match.mode == "match"
end)

-- MatchChanged also supplies the current score when loading mid-match.
rl.on("MatchChanged", function(match)
    local score = match.score
    if not score then
        return { lead = { text = "—", state = "waiting" } }
    end

    local gap = score.blue - score.orange
    if gap == 0 then
        return { lead = { text = "TIED", state = "tied" } }
    end

    local team = gap > 0 and "BLUE" or "ORANGE"
    local text = string.format("%s +%d", team, math.abs(gap))
    return { lead = { text = text, state = team } }
end)
