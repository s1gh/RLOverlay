-- The host counts prior matches. This widget only stores personal notes.
local listed, dirty, matchId = {}, true, nil

local function noteKey(player)
    return rl.player_id() .. "/" .. player.id
end

local function render()
    dirty = false
    local view = {}
    for i = 1, 3 do
        view["name"..i], view["count"..i], view["note"..i] = "", "", ""
    end
    if not rl.player_id() then
        view.name1 = "Select your account"
        view.note1 = "Run player.list in the console"
        return view
    end

    local n = 0
    for _, p in ipairs(rl.opponents()) do
        local prior = p.previousMatches
        if prior and (prior > 0 or not rl.setting("returningOnly")) then
            n = n + 1
            if n <= 3 then
                view["name"..n] = p.name or "Unknown"
                view["count"..n] = prior == 0 and "NEW" or string.format("%d", prior)
                if rl.setting("showNotes") then
                    view["note"..n] = rl.store.get(noteKey(p)) or ""
                end
            end
        end
    end
    if n == 0 then
        view.name1 = "Waiting for rivals"
        if rl.me() and rl.setting("returningOnly") then view.name1 = "No returning rivals" end
    elseif n > 3 then
        view.note3 = string.format("+%d more · rivals.list", n - 3)
    end
    return view
end

local function refresh() dirty = true end
rl.on("PlayerJoined", refresh)
rl.on("PlayerLeft", refresh)
rl.on("OpponentEncountered", render)
rl.on("SettingsChanged", render)
rl.on("IdentityChanged", render)
rl.on("HistoryReset", render)
rl.on("StateUpdated", function(match)
    if match.matchId ~= matchId then
        matchId, dirty, listed = match.matchId, true, {}
    end
    if dirty and not match.isReplay then return render() end
end)
local function reset()
    listed, dirty = {}, true
    return {name1="Waiting for match", name2="", name3="", note1="", note2="",
            note3="", count1="", count2="", count3=""}
end
rl.on("Disconnected", reset)
rl.on("MatchDestroyed", reset)
rl.on("MatchCreated", reset)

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
            if output ~= "" then output = output .. "\n" end
            output = output .. string.format("%d. %s (%s)%s", #listed,
                p.name or "Unknown", prior, note and " — "..note or "")
        end
    end
    return output ~= "" and output or "No identified opponents"
end)

rl.registerCommand("note", "Use rivals.note N text or rivals.note N - to clear", function(args)
    local number, text = args:match("^(%d+) (.+)$")
    local key = listed[tonumber(number)]
    for _, p in ipairs(rl.opponents()) do
        if key == noteKey(p) then
            if text == "-" then text = nil end
            rl.store.set(key, text)
            return text and "Note updated" or "Note cleared", render()
        end
    end
    return "Run rivals.list, then rivals.note N text"
end, function(args)
    if args:match("^%d+$") then return {["-"]="Clear note", [""]="Enter a note"} end
    if args ~= "" then return end
    local choices = {}
    for _, p in ipairs(rl.opponents()) do
        for i, key in ipairs(listed) do
            if key == noteKey(p) then choices[tostring(i)] = p.name or "Unknown" end
        end
    end
    if not next(choices) then choices[""] = "Run rivals.list first" end
    return choices
end)

rl.registerCommand("reset", "Clear all notes for the selected account", function(args)
    if args ~= "notes" then return "Use rivals.reset notes" end
    local id = rl.player_id()
    if not id then return "Select your account first" end
    local count = rl.store.clearPrefix(id .. "/")
    return string.format("Cleared %d notes", count), render()
end, function(args)
    if args == "" then return {notes="Clear your notes and keep encounter history"} end
end)
