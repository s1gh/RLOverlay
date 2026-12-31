-- plugin.json controls visibility. Shots still update while the widget is hidden.
-- Return only the labels that change. The title stays as defined in plugin.json.
rl.on("TeamShotsChanged", function(shots)
    return { blue = shots.blue, orange = shots.orange }
end)
