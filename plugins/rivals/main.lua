-- The host counts prior matches. This widget only stores personal notes.
local listed, matchId = {}, nil
local hasOtherPlayers = false

local function noteKey(player)
    return rl.player_id() .. "/" .. player.id
end

-- The platform comes from the ID, never from a player's display name.
local badges = {
    bot = "BOT",
    steam = "STEAM",
    epic = "EPIC",
    playstation = "PSN",
    xbox = "XBOX",
    switch = "SWITCH",
}
local aliases = {
    psn = "playstation",
    ps4 = "playstation",
    ps5 = "playstation",
    sony = "playstation",
    xboxone = "xbox",
    xbl = "xbox",
    xboxseries = "xbox",
    xsx = "xbox",
    nswitch = "switch",
    nintendo = "switch",
    nintendoswitch = "switch",
}

local function platform(player)
    if player.isBot then
        return "bot"
    end
    local key = (player.platform or ""):lower()
    return aliases[key] or key
end

local function countLabel(p)
    if p.isMe then
        return "YOU", "self"
    end
    if p.isBot then
        return "—", "tag"
    end
    if p.isTeammate then
        return "ALLY", "tag"
    end
    local n = p.previousMatches
    if not n then
        return "—", "tag"
    end
    if n == 0 then
        return "NEW", "new"
    end
    if n > 999 then
        return "999+", "wide"
    end
    return string.format("×%d", n), n >= 100 and "wide" or "seen"
end

local function render(roster)
    local players, blue, orange = {}, 0, 0
    local best, second = 0, 0
    local returning = rl.setting("returningOnly")
    local hideSelf = rl.setting("hideSelf")
    local notes = rl.setting("showNotes")
    -- Pin the selected player and keep their teammates directly below them.
    local firstTeam = 0
    for _, p in ipairs(roster) do
        if p.isMe and (p.team == 0 or p.team == 1) then
            firstTeam = p.team
            if not hideSelf and not returning then
                players[1] = p
            end
            break
        end
    end
    for _, team in ipairs({ firstTeam, 1 - firstTeam }) do
        for _, p in ipairs(roster) do
            if p.team == team then
                if team == 0 then
                    blue = blue + 1
                else
                    orange = orange + 1
                end
                local count = p.previousMatches or 0
                if not p.isMe and (not returning or count > 0) then
                    players[#players + 1] = p
                    if count > best then
                        best, second = count, best
                    elseif count > second then
                        second = count
                    end
                end
            end
        end
    end

    -- A solo player has nobody to look up, even with their own row enabled.
    hasOtherPlayers = #players > 1 or (#players == 1 and not players[1].isMe)
    local hasRows = #players > 0
    local view = {
        emptyRow = { visible = not hasRows },
        empty = hasRows and "" or "Waiting for players",
        blue = blue,
        orange = orange,
    }
    for i = 1, 8 do
        local p = players[i]
        local key = p and platform(p)
        local gold = best >= 2 and best > second and p ~= nil and p.previousMatches == best
        local note, count, state = "", "", ""
        if p then
            count, state = countLabel(p)
            if notes and p.previousMatches ~= nil then
                note = p.note or (p.id and rl.store.get(noteKey(p))) or ""
            end
        end
        view["row" .. i] = { visible = p ~= nil and not gold }
        view["gold" .. i] = { visible = gold }
        view["team" .. i] = { visible = p ~= nil, state = p and p.team == 0 and "blue" or "orange" }
        for icon in pairs(badges) do
            view[icon .. i] = { visible = icon == key }
        end
        view["platform" .. i] = { visible = p ~= nil, text = p and (badges[key] or p.platform or "—") or "" }
        view["name" .. i] =
            { visible = p ~= nil, text = p and (p.name or "Unknown") or "", state = note ~= "" and "noted" or "plain" }
        view["note" .. i] = { visible = note ~= "", text = note }
        if gold then
            state = state == "wide" and "goldWide" or "gold"
        end
        view["count" .. i] = { visible = p ~= nil, text = count, state = state, animation = gold and "glow" or nil }
    end
    return view
end

local function refresh()
    return render(rl.players())
end

rl.visibleWhen(function(m)
    return m.mode == "match" and m.phase ~= "lobby" and not m.isSpectating and m.isOnTeam ~= false and hasOtherPlayers
end)

-- A join packet has no team. The next live roster tells us who is an opponent.
rl.on("RosterChanged", function(event)
    if matchId ~= event.matchId then
        matchId, listed = event.matchId, {}
    end
    return refresh()
end)
rl.on("Preview", function()
    return render({
        { name = "River", team = 0, platform = "Steam", previousMatches = 12, note = "Fast kickoffs" },
        { name = "Spectre", team = 0, platform = "PS4", previousMatches = 3, note = "Watch the backboard" },
        { name = "Nova", team = 0, platform = "Epic", previousMatches = 0 },
        { name = "Comet", team = 0, platform = "XboxOne", previousMatches = 0 },
        { name = "Alex", team = 1, platform = "Steam", isMe = true },
        { name = "Sora", team = 1, platform = "XboxOne", isTeammate = true },
        { name = "Tundra", team = 1, platform = "Switch", isTeammate = true },
        { name = "Scout", team = 1, isBot = true },
    })
end)
rl.on("SettingsChanged", refresh)
rl.on("IdentityChanged", function()
    listed = {}
    return refresh()
end)
rl.on("HistoryReset", refresh)

local function reset()
    matchId, listed = nil, {}
    return render({})
end
rl.on("Disconnected", reset)
rl.on("MatchDestroyed", reset)
rl.on("MatchCreated", reset)
rl.on("ReplayCreated", reset)

rl.registerCommand("list", "List current opponents, previous meetings and notes", function()
    listed = {}
    local output = ""
    for _, p in ipairs(rl.opponents()) do
        if p.previousMatches then
            local key = noteKey(p)
            listed[#listed + 1] = key
            local note = rl.store.get(key)
            local prior = p.previousMatches == 1 and "1 previous match"
                or string.format("%d previous matches", p.previousMatches)
            if output ~= "" then
                output = output .. "\n"
            end
            output = output
                .. string.format(
                    "%d. [%s] %s (%s)%s",
                    #listed,
                    p.platform or "?",
                    p.name or "Unknown",
                    prior,
                    note and " — " .. note or ""
                )
        end
    end
    return output ~= "" and output or "No identified opponents"
end)

rl.registerCommand("note", "Set a note with N text or clear it with N -", function(args)
    local number, text = args:match("^(%d+) (.+)$")
    local key = listed[tonumber(number)]
    for _, p in ipairs(rl.opponents()) do
        if key == noteKey(p) then
            if text == "-" then
                text = nil
            end
            rl.store.set(key, text)
            return text and "Note updated" or "Note cleared", refresh()
        end
    end
    return "Run plugin.rivals.list, then plugin.rivals.note N text"
end, function(args)
    if args:match("^%d+$") then
        return { ["-"] = "Clear note", [""] = "Enter a note" }
    end
    if args ~= "" then
        return
    end
    local choices = {}
    for _, p in ipairs(rl.opponents()) do
        for i, key in ipairs(listed) do
            if key == noteKey(p) then
                choices[tostring(i)] = p.name or "Unknown"
            end
        end
    end
    if not next(choices) then
        choices[""] = "Run plugin.rivals.list first"
    end
    return choices
end)

rl.registerCommand("reset", "Clear all notes for the selected account", function(args)
    if args ~= "notes" then
        return "Use plugin.rivals.reset notes"
    end
    local id = rl.player_id()
    if not id then
        return "Select your account first"
    end
    local count = rl.store.clearPrefix(id .. "/")
    return string.format("Cleared %d notes", count), refresh()
end, function(args)
    if args == "" then
        return { notes = "Delete all opponent notes and keep encounter history" }
    end
end, { notes = "Delete notes" })
