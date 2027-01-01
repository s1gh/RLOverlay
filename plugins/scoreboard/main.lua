rl.visibleWhen(function(m)
    return m.score ~= nil and m.seconds ~= nil
end)

-- Keep the last 32 observed goals across plugin reloads in this match.
local history = rl.store.match
local limit = 32
local regulation = 300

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

local function lastGoal(view, team, seconds, overtime, name, speed)
    local position = overtime and 1 or progress(seconds)
    view.latest = { fill = position, visible = team ~= "" }
    view.scorer = { text = name or "—", state = team }
    view.speed = speed and math.floor(speed + 0.5) or "—"
    -- Project the marker center onto the wider timestamp's available travel.
    local stamp = (8 + 334 * position - 26) / 298
    view.stamp = { text = (overtime and "+" or "") .. clock(seconds), state = team, fill = stamp }
    view.start = { visible = stamp > 0.12 }
    view["end"] = { visible = stamp < 0.88 }
end

local function goalCount()
    return math.floor(tonumber(history.get("count")) or 0)
end

rl.on("Loaded", function()
    local count = goalCount()
    if count == 0 then
        return
    end
    local view = {}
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

rl.on("MatchReset", function()
    local view = {
        blue = 0, orange = 0, blueShots = 0, orangeShots = 0, blueSaves = 0, orangeSaves = 0,
        clock = { text = "-:--", state = "" }, phase = { text = "WAITING", state = "" },
        scorer = { text = "—", state = "" }, stamp = "", speed = "—",
        latest = { visible = false }, elapsed = { fill = 0 }, cursor = { fill = 0 },
        start = { visible = true }, ["end"] = { visible = true },
    }
    for i = 1, limit do
        view["goal" .. i] = { visible = false }
    end
    return view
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
    return { blueShots = event.blue, orangeShots = event.orange }
end)

rl.on("MatchChanged", function(match)
    local overtime = match.isOvertime
    local state = overtime and "overtime" or ""
    local view = { phase = { text = overtime and "OVERTIME" or "", state = state } }
    if match.seconds then
        local position = overtime and 1 or progress(match.seconds)
        view.clock = { text = clock(match.seconds), state = state }
        view.elapsed, view.cursor = { fill = position }, { fill = position }
    end
    if match.score then
        view.blue = { text = match.score.blue, animation = "pop" }
        view.orange = { text = match.score.orange, animation = "pop" }
    end
    if not match.isReplay and match.phase ~= "replay" then
        totals(view)
    end
    return view
end)

rl.on("GoalScored", function(event)
    local match = rl.match()
    if match.isSavedReplay or not match.seconds then
        return
    end
    local player = event.scorer or {}
    local team = event.scoringTeam == 0 and "blue" or event.scoringTeam == 1 and "orange" or ""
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
    local view = {}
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
    return view
end)
