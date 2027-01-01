local modes = { coop = "CO-OP", versus = "VERSUS", lockout = "LOCKOUT" }
local names = {
    goals = "Goals", assists = "Assists", saves = "Saves", shots = "Shots",
    demos = "Demos", wins = "Wins", otWins = "OT win", score = "Points",
}
local short = {
    ["Double tap"] = "Double\ntap", ["Fake an opponent"] = "Fake a\nrival",
    ["Bump goal"] = "Bump\ngoal", ["Spot matching cars"] = "Matching\ncars",
    ["See a triple commit"] = "Triple\ncommit", ["See an open net miss"] = "Open net\nmiss",
    ["Score from the wall"] = "Wall goal", ["Rule 1"] = "Rule 1",
}

local function render(room)
    local me = room.players[room.me + 1]
    local view, count = {}, 0
    for i, square in ipairs(room.card) do
        local n = me.progress[i] or 0
        local owner = room.owners[tostring(i - 1)]
        local done = n >= square.target
        local state = "open"
        local text = short[square.label] or square.label
        if square.stat == "free" then
            text = "FREE"
        elseif square.stat == "manual" then
            state = "manual"
        else
            local title = names[square.stat] or square.stat
            if square.singleMatch then title = title .. " *" end
            text = title .. "\n" .. string.format("%d/%d", n, square.target)
        end
        if owner ~= nil and owner ~= room.me then
            state = "locked"
        elseif done then
            state = "done"
            count = count + 1
        end
        view["cell" .. (i - 1)] = { text = text, state = state }
    end
    view.title = "BINGO   /   " .. modes[room.mode]
    view.count = count .. "  /  25"
    view.footer = "* One match    ·    Amber = click after play"
    if room.mode ~= "coop" then
        local rival = room.players[2 - room.me]
        local score = 0
        for i, square in ipairs(room.card) do
            if rival.progress[i] >= square.target then score = score + 1 end
        end
        view.footer = rival.name .. "   " .. score .. "/25    ·    * One match"
    end
    if room.winner then
        view.footer = room.mode == "coop" and "BINGO!   Your team won" or ("BINGO!   " .. room.winner .. " won")
    elseif not room.online then
        view.footer = "Reconnecting…"
    end
    return view
end

rl.on("BingoState", render)
rl.on("Preview", function()
    local card, progress = {}, {}
    local sample = {
        { "goals", 3, 3 }, { "shots", 5, 2, true }, "Bump goal", { "otWins", 1, 0 }, "See a triple commit",
        { "score", 500, 330, true }, "Rule 1", { "saves", 7, 4 }, { "saves", 3, 1, true }, "Fake an opponent",
        "Score from the wall", { "wins", 2, 2 }, { "free", 1, 1 }, { "demos", 2, 1, true }, { "goals", 3, 2, true },
        { "shots", 12, 8 }, { "assists", 2, 1, true }, { "assists", 1, 1 }, { "demos", 1, 1 }, "Spot matching cars",
        { "goals", 10, 6 }, { "assists", 5, 3 }, "See an open net miss", { "demos", 5, 2 }, "Double tap",
    }
    for i, item in ipairs(sample) do
        if type(item) == "string" then
            card[i] = { label = item, stat = "manual", target = 1 }
            progress[i] = 0
        else
            card[i] = { stat = item[1], target = item[2], singleMatch = item[4] }
            progress[i] = item[3]
        end
    end
    return render({ players = { { progress = progress } }, card = card, me = 0, mode = "coop", owners = {}, online = true })
end)
