rl.visibleWhen(function(m)
    return m.score ~= nil and m.seconds ~= nil
end)

-- Older hosts only have plugin-local match storage.
local history = rl.store.match
local limit = 32
local regulation = 300
local hasGoal = false

local function clock(seconds)
    seconds = math.max(0, math.floor(seconds))
    return string.format("%d:%02d", seconds // 60, seconds % 60)
end

local function progress(seconds)
    return math.max(0, math.min(1, 1 - seconds / regulation))
end

local function goalMarker(team, position)
    return {
        text = team == "blue" and "●" or "◆",
        state = team .. "Dot",
        fill = position,
        visible = true,
    }
end

local function showDetails(view, show)
    hasGoal = show
    view.empty = { visible = not show, text = "No goals yet" }
    view.lastTitle = { visible = show }
    view.divider = { visible = show }
    view.unit = { visible = show }
end

local function lastGoal(view, team, seconds, overtime, name, speed)
    local position = overtime and 1 or progress(seconds)
    view.latest = { fill = position, visible = team ~= "" }
    showDetails(view, true)
    view.scorer = { text = name or "—", state = team, visible = true }
    view.speed = { text = speed and math.floor(speed + 0.5) or "—", visible = true }
    view.stamp = (overtime and "+" or "") .. clock(seconds)
end

local function teamName(team)
    return team == 0 and "blue" or team == 1 and "orange" or ""
end

-- Rebuild from a snapshot, never replay goal callbacks or increment scores.
local function restoreGoals(view)
    local goals = rl.recent_goals and rl.recent_goals()
    if not goals or #goals == 0 then
        return false
    end
    for i, goal in ipairs(goals) do
        local team = teamName(goal.scoringTeam)
        local seconds = math.max(0, math.floor(goal.seconds))
        local position = goal.isOvertime and 1 or progress(seconds)
        view["goal" .. i] = team ~= "" and goalMarker(team, position) or { visible = false }
        if i == #goals then
            lastGoal(view, team, seconds, goal.isOvertime, goal.name, goal.speed)
        end
    end
    return true
end

local function goalCount()
    return math.floor(tonumber(history.get("count")) or 0)
end

rl.on("Loaded", function()
    local view = {}
    if restoreGoals(view) then
        return view
    end
    local count = goalCount()
    if count == 0 then
        return
    end
    for i = 1, math.min(count, limit) do
        local team = history.get("team" .. i)
        if team ~= "" then
            view["goal" .. i] = goalMarker(team, history.get("position" .. i))
        end
    end
    lastGoal(
        view,
        history.get("lastTeam"),
        history.get("seconds"),
        history.get("ot"),
        history.get("scorer"),
        history.get("speed")
    )
    return view
end)

-- Each segment represents one shot or save. Numbers remain exact past ten.
local function withMeters(view)
    if view.blueShots then
        view.shotsBarBlue = { fill = view.blueShots / 10 }
        view.shotsBarOrange = { fill = view.orangeShots / 10 }
    end
    if view.blueSaves then
        view.savesBarBlue = { fill = view.blueSaves / 10 }
        view.savesBarOrange = { fill = view.orangeSaves / 10 }
    end
    return view
end

rl.on("MatchReset", function()
    local view = {
        blue = 0, orange = 0, blueShots = 0, orangeShots = 0, blueSaves = 0, orangeSaves = 0,
        period = { text = "WAITING", state = "" }, teamBlue = "BLUE", teamOrange = "ORANGE",
        clock = { text = "-:--", state = "" }, phase = { text = "WAITING", state = "" },
        scorer = { text = "—", state = "", visible = false }, stamp = "", speed = { visible = false },
        latest = { visible = false }, elapsed = { fill = 0 }, cursor = { fill = 0 },
    }
    showDetails(view, false)
    for i = 1, limit do
        view["goal" .. i] = { visible = false }
    end
    return withMeters(view)
end)

-- Sample the roster on clock and score changes, never on every render frame.
local function totals(view)
    local shots, saves = { [0] = 0, 0 }, { [0] = 0, 0 }
    for _, player in ipairs(rl.players()) do
        local team = player.team
        if team == 0 or team == 1 then
            shots[team] = shots[team] + (player.shots or 0)
            saves[team] = saves[team] + (player.saves or 0)
        end
    end
    view.blueShots, view.orangeShots = shots[0], shots[1]
    view.blueSaves, view.orangeSaves = saves[0], saves[1]
end

-- Shots can arrive between clock ticks, including just before a replay.
rl.on("TeamShotsChanged", function(event)
    return withMeters({ blueShots = event.blue, orangeShots = event.orange })
end)

local function teamNames(view)
    local game = (rl.raw.state() or {}).Game or {}
    view.teamBlue, view.teamOrange = "BLUE", "ORANGE"
    for _, team in ipairs(game.Teams or {}) do
        if type(team.Name) == "string" and team.Name ~= "" then
            if team.TeamNum == 0 then view.teamBlue = team.Name end
            if team.TeamNum == 1 then view.teamOrange = team.Name end
        end
    end
    return view
end

rl.on("SettingsChanged", function(settings)
    if settings.style == "Pit Wall" then
        return teamNames({})
    end
end)

rl.on("MatchChanged", function(match)
    local overtime = match.isOvertime
    local state = overtime and "overtime" or ""
    local view = { phase = { text = overtime and "OVERTIME" or "", state = state } }
    view.period = { text = overtime and "OVERTIME" or "REGULATION", state = state }
    if rl.setting("style") == "Pit Wall" then
        teamNames(view)
    end
    if match.seconds then
        local position = overtime and 1 or progress(match.seconds)
        view.clock = { text = clock(match.seconds), state = state }
        view.elapsed, view.cursor = { fill = position }, { fill = position }
    end
    if match.score then
        if not hasGoal and match.score.blue + match.score.orange > 0 then
            if not restoreGoals(view) then
                view.empty = { text = "Last goal unavailable", visible = true }
            end
        elseif not hasGoal then
            view.empty = { text = "No goals yet", visible = true }
        end
        view.blue = { text = match.score.blue, animation = "pop" }
        view.orange = { text = match.score.orange, animation = "pop" }
    end
    if not match.isReplay and match.phase ~= "replay" then
        totals(view)
    end
    return withMeters(view)
end)

rl.on("GoalScored", function(event)
    local view = {}
    if restoreGoals(view) then
        return view
    end
    local match = rl.match()
    if match.isSavedReplay or not match.seconds then
        return
    end
    local player = event.scorer or {}
    local team = teamName(event.scoringTeam)
    local seconds = math.max(0, math.floor(match.seconds))
    local overtime = event.isOvertime or match.isOvertime or false
    local speed = event.ball.speed
    -- JSON-backed counters come back as floats. Label suffixes must be integers.
    local count = goalCount() + 1
    local slot = (count - 1) % limit + 1
    local position = overtime and 1 or progress(seconds)
    history.set("count", count)
    history.set("team" .. slot, team)
    history.set("position" .. slot, position)
    history.set("lastTeam", team)
    history.set("seconds", seconds)
    history.set("ot", overtime)
    history.set("scorer", player.name)
    history.set("speed", speed)

    -- The score packet can arrive either side of the goal. Never add a point here.
    view["goal" .. slot] = team ~= "" and goalMarker(team, position) or { visible = false }
    lastGoal(view, team, seconds, overtime, player.name, speed)
    return view
end)

-- Settings uses a simulated 3-2 match. Never write preview goals to history.
rl.on("Preview", function(match)
    if not match.score or match.score.blue ~= 3 or match.score.orange ~= 2 or match.seconds ~= 213 then
        return
    end
    ---@type RL.View
    local view = { blueShots = 9, orangeShots = 6, blueSaves = 3, orangeSaves = 5 }
    for i, seconds in ipairs({ 291, 275, 259, 245, 229 }) do
        local team = (i == 2 or i == 3) and "orange" or "blue"
        view["goal" .. i] = goalMarker(team, progress(seconds))
    end
    lastGoal(view, "blue", 229, false, "Alex", 114)
    return withMeters(view)
end)
