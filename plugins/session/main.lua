-- One result per match ID, scoped to the selected account.
local account, results, seen, session

local function newSession()
    return {wins=0, losses=0, streak=0, best=0, recent=""}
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
    results = account and rl.store.get(account) or ""
    seen, session = {}, newSession()
    for result, guid in results:gmatch("([WL])([^\n]+)\n") do
        seen[guid] = true
        count(session, result)
    end
end

local function badge(s)
    if not s.last then return "idle", 0 end
    if s.last == "L" then return "loss", 0 end
    if s.streak >= 10 then return "crown", 4 end
    if s.streak >= 7 then return "flame", 3 end
    if s.streak >= 5 then return "storm", 2 end
    if s.streak >= 3 then return "wings", 1 end
    return "win", 1
end

local function compact(n)
    return n > 999 and "999+" or n
end

local function display(s, animate)
    local games = s.wins + s.losses
    local stage, impact = badge(s)
    local preview = s ~= session
    local view = {
        heading={text=preview and "PREVIEW" or "SESSION", state=preview and "preview" or "normal"},
        best=s.best > 0 and "BEST   "..compact(s.best) or "BEST   —",
        wins={text=compact(s.wins), state=s.wins >= 100 and "wide" or "normal"},
        losses={text=compact(s.losses), state=s.losses >= 100 and "wide" or "normal"},
        rate=games > 0 and string.format("%.0f%%", 100 * s.wins / games) or "—",
        glow={state=stage},
        shield={visible=s.streak < 3 or s.last == "L"},
        streak={text=s.last and compact(s.streak) or "—",
                state=s.streak >= 100 and "wide" or stage, impact=animate and impact or 0},
        caption={text=not s.last and "NO STREAK" or s.last == "W" and "WIN STREAK" or "LOSS STREAK", state=stage}
    }
    for _, name in ipairs({"wings", "storm", "flame", "crown"}) do
        view[name] = {visible=stage == name}
    end
    -- The newest result always lands under the arrow.
    for i = 1, 8 do
        local pos = #s.recent + i - 8
        local result = pos > 0 and s.recent:sub(pos, pos) or ""
        view["r"..i] = {text=result, state=result == "" and "empty" or result}
    end
    return view
end

local function refresh()
    load()
    return display(session)
end
rl.on("StateUpdated", function()
    if not session or account ~= rl.player_id() then return refresh() end
end)
rl.on("IdentityChanged", refresh)
rl.on("MatchEnded", function(e)
    if not session or account ~= rl.player_id() then load() end
    if not account or not e.matchId or e.won == nil or seen[e.matchId] then return end
    local result = e.won and "W" or "L"
    seen[e.matchId] = true
    count(session, result)
    results = results .. result .. e.matchId .. "\n"
    rl.store.set(account, results)
    return display(session, true)
end)

local function preview(args)
    if args == "off" then return "Showing your session", refresh() end
    if not session then load() end
    local sample = newSession()
    args = args:upper()
    if #args > 64 or not args:match("^[WL]+$") then return "Use session.preview WLWWW or session.preview off" end
    for result in args:gmatch(".") do count(sample, result) end
    return "Preview only. Run session.preview off to return.", display(sample, true)
end

rl.on("Preview", function()
    local _, view = preview("WWLWWWWW")
    return view
end)

rl.registerCommand("preview", "Show sample results, e.g. session.preview WLWWW. Use off to return.", preview, function(args)
    if args ~= "" then return end
    return {off="Return to your session", WLWWW="Example results",
            WWWWWWWWWW="Preview the crown", [""]="Enter up to 64 wins (W) and losses (L)"}
end)
rl.registerCommand("reset", "Clear this account's session record", function(args)
    if args ~= "" then return "Use session.reset" end
    if not rl.player_id() then return "Select your account first" end
    rl.store.set(rl.player_id(), nil)
    return "Session reset", refresh()
end)
