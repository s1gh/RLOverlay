-- Visibility only controls drawing. Shots still update during goal replays.
rl.visibleWhen(function(match)
    return match.mode == "match" and (match.phase == "live" or match.phase == "unknown")
end)

-- Return only the labels that change. The title stays as defined in plugin.json.
rl.on("TeamShotsChanged", function(shots)
    return { blue = shots.blue, orange = shots.orange }
end)
