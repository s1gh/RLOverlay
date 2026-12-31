-- One result per match ID, scoped to the selected account.
local account, results, seen, session

rl.visibleWhen(function(m)
    return m.mode == "match" and not m.isSpectating and m.isOnTeam ~= false
end)

local function newSession()
    return { wins = 0, losses = 0, streak = 0, best = 0, recent = "" }
end

local function count(s, result)
    s.streak = result == s.last and s.streak + 1 or 1
    s.last = result
    if result == "W" then
        s.wins = s.wins + 1
        s.best = math.max(s.best, s.streak)
    else
        s.losses = s.losses + 1
    end
    s.recent = (s.recent .. result):sub(-8)
end

local function load()
    account = rl.player_id()
    local saved = account and rl.store.get(account)
    results = type(saved) == "string" and saved or ""
    seen, session = {}, newSession()
    for result, guid in results:gmatch("([WL])([^\n]+)\n") do
        seen[guid] = true
        count(session, result)
    end
end

local function badge(s)
    if not s.last then
        return "idle"
    end
    if s.last == "L" then
        return "loss"
    end
    if s.streak >= 10 then
        return "crown", "shockwave"
    end
    if s.streak >= 7 then
        return "flame", "slam"
    end
    if s.streak >= 5 then
        return "storm", "bounce"
    end
    if s.streak >= 3 then
        return "wings", "pop"
    end
    return "win", "pop"
end

local function compact(n)
    return n > 999 and "999+" or n
end

local function display(s, animate)
    local games = s.wins + s.losses
    local stage, animation = badge(s)
    local preview = s ~= session
    local showGames = rl.setting("summary") == "Games played"
    local recent = rl.setting("recentGames")
    local view = {
        heading = { text = preview and "PREVIEW" or "SESSION", state = preview and "preview" or "normal" },
        best = s.best > 0 and "BEST   " .. compact(s.best) or "BEST   —",
        wins = { text = compact(s.wins), state = s.wins >= 100 and "wide" or "normal" },
        losses = { text = compact(s.losses), state = s.losses >= 100 and "wide" or "normal" },
        rateLabel = showGames and "GAMES" or "WIN RATE",
        rate = showGames and compact(games) or games > 0 and string.format("%.0f%%", 100 * s.wins / games) or "—",
        glow = { state = stage },
        shield = { visible = s.streak < 3 or s.last == "L" },
        streak = {
            text = s.last and compact(s.streak) or "—",
            state = s.streak >= 100 and "wide" or stage,
            animation = animate and animation or nil,
        },
        caption = {
            text = not s.last and "NO STREAK" or s.last == "W" and "WIN STREAK" or "LOSS STREAK",
            state = stage,
        },
    }
    for _, name in ipairs({ "wings", "storm", "flame", "crown" }) do
        view[name] = { visible = stage == name }
    end
    -- The newest result always lands under the arrow.
    for i = 1, 8 do
        local pos = #s.recent + i - 8
        local result = i > 8 - recent and pos > 0 and s.recent:sub(pos, pos) or ""
        view["r" .. i] = { text = result, state = result == "" and "empty" or result }
    end
    return view
end

local function refresh()
    load()
    return display(session)
end
rl.on("Loaded", refresh)
rl.on("IdentityChanged", refresh)
rl.on("SettingsChanged", function()
    return display(session)
end)

local function record(id, won)
    if not id or id == "" or won == nil or rl.match().isSpectating then
        return
    end
    if not session or account ~= rl.player_id() then
        load()
    end
    if not account or seen[id] then
        return
    end
    local result = won and "W" or "L"
    seen[id] = true
    count(session, result)
    results = results .. result .. id .. "\n"
    rl.store.set(account, results)
    return display(session, true)
end

local function recordWinner(id, team)
    if team ~= 0 and team ~= 1 then
        return
    end
    local me = rl.me()
    if me and (me.team == 0 or me.team == 1) then
        return record(id, me.team == team)
    end
end

-- Overtime ends on the goal. MatchEnded can arrive after the replay.
rl.on("GoalScored", function(e)
    if e.isOvertime and e.scorer and rl.match().mode == "match" then
        return recordWinner(e.matchId, e.scorer.team)
    end
end)
rl.on("MatchChanged", function(m)
    if m.mode == "match" and m.winner then
        return recordWinner(m.matchId, m.winner)
    end
end)
rl.on("MatchEnded", function(e)
    return record(e.matchId, e.won)
end)

local function preview(args)
    if args == "off" then
        return "Showing your session", refresh()
    end
    if not session then
        load()
    end
    local sample = newSession()
    args = args:upper()
    if #args > 64 or not args:match("^[WL]+$") then
        return "Use plugin.session.preview WLWWW or plugin.session.preview off"
    end
    for result in args:gmatch(".") do
        count(sample, result)
    end
    return "Preview only. Run plugin.session.preview off to return.", display(sample, true)
end

rl.on("Preview", function()
    local _, view = preview("WWLWWWWW")
    return view
end)

rl.registerCommand(
    "preview",
    "Preview a sequence of wins and losses (WLWWW). Use off to return.",
    preview,
    function(args)
        if args ~= "" then
            return
        end
        return {
            off = "Return to your session",
            WLWWW = "Example results",
            WWWWWWWWWW = "Preview the crown",
            [""] = "Enter up to 64 wins (W) and losses (L)",
        }
    end
)
rl.registerCommand("reset", "Clear wins, losses, streaks and recent results", function(args)
    if args ~= "" then
        return "Use plugin.session.reset"
    end
    local id = rl.player_id()
    if not id then
        return "Select your account first"
    end
    rl.store.set(id, nil)
    return "Session reset", refresh()
end, nil, "Reset session")
