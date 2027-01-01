-- Live ball and goal packets use km/h despite the Stats API unit labels.
-- Keep records unrounded and convert only for display.
local matchId, current, peak, goal, shown
local finished = false
local mph = rl.setting("units") == "mph"

local function postMatch(match)
    return match.phase == "ended" or match.phase == "podium"
end

local function speed(value)
    if type(value) == "number" and value >= 0 then
        return value
    end
end

local function rounded(value)
    if not value then
        return "—"
    end
    if mph then
        value = value / 1.609344
    end
    return math.floor(value + 0.5)
end

local function fast(value)
    return value ~= nil and value >= 144
end

local function render()
    shown = rounded(current)
    return {
        speed = { text = shown, state = fast(current) and "fast" or "" },
        unit = mph and "MPH" or "KM/H",
        meter = { fill = (current or 0) / 216 },
        peak = { text = rounded(peak), animation = peak and "pulse" or nil },
        goal = { text = rounded(goal), animation = goal and "pop" or nil },
    }
end

local function reset()
    finished = false
    matchId, current, peak, goal = nil, nil, nil, nil
    return render()
end

-- Keep only the latest match. Replays and sessions without a GUID never save.
local function selectMatch(id)
    if not id or id == "" or id == matchId then
        return
    end
    matchId, finished, peak, goal, shown = id, false, nil, nil, nil
    if rl.store.get("match") == id then
        peak = speed(rl.store.get("peak"))
        goal = speed(rl.store.get("goal"))
    end
end

local function saveRecords()
    if not matchId or matchId:match("^demo%-") then
        return
    end
    rl.store.set("match", matchId)
    rl.store.set("peak", peak)
    rl.store.set("goal", goal)
end

-- The rematch screen keeps sending ball speeds from background highlights.
local function finish()
    if finished then
        return
    end
    finished, current = true, nil
    return render()
end

local function snapshot(match)
    if postMatch(match) then
        if not finished then
            selectMatch(match.matchId)
        end
        return finish()
    end
    local replay = match.isReplay or match.isSavedReplay or match.phase == "replay"
    if not replay then
        selectMatch(match.matchId)
    end
    if finished then
        return
    end

    local wasFast = fast(current)
    current = match.ball.speed
    if not replay and current and (not peak or current > peak) then
        if rounded(current) ~= rounded(peak) then
            shown = nil
        end
        peak = current
        saveRecords()
    end
    if rounded(current) ~= shown or wasFast ~= fast(current) then
        return render()
    end
end

rl.on("MatchEnded", finish)
rl.on("PodiumStarted", finish)
rl.on("StateUpdated", snapshot)
rl.on("GoalScored", function(e)
    selectMatch(e.matchId)
    local value = e.ball.speed
    if not finished and speed(value) and (not goal or value > goal) then
        goal = value
        saveRecords()
        return render()
    end
end)
rl.on("SettingsChanged", function()
    mph = rl.setting("units") == "mph"
    return render()
end)
rl.on("MatchReset", reset)
rl.on("Preview", function()
    current, peak, goal = 128, 155, 113
    return render()
end)
