local modes = { solo = "SOLO", coop = "CO-OP", versus = "VERSUS", lockout = "LOCKOUT" }
local names = {
    goals = "Goals", assists = "Assists", saves = "Saves", shots = "Shots",
    demos = "Demos", wins = "Wins", otWins = "OT win", score = "Points",
}
local function render(room)
    local me = room.players[room.me + 1]
    local view, count = {}, 0
    for i, square in ipairs(room.card) do
        local n = me.progress[i] or 0
        local owner = room.owners[tostring(i - 1)]
        local done = n >= square.target
        local state = "open"
        local text = square.shortLabel or square.label
        if square.stat == "free" then
            text = "FREE"
        elseif square.stat == "manual" then
            state = "manual"
        else
            local title = square.shortLabel or names[square.stat] or square.stat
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
    if room.mode == "versus" or room.mode == "lockout" then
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
    -- Offline layout sample. Live challenges always come from the room.
    local stats = { "goals", "assists", "shots", "saves", "demos" }
    for i = 1, 25 do
        local target = 1 + i % 5
        card[i] = { stat = stats[1 + (i * 3 + i // 5) % #stats], target = target, singleMatch = i % 3 == 0 }
        progress[i] = i % (target + 1)
        if i == 13 then
            card[i] = { stat = "free", target = 1 }
            progress[i] = 1
        elseif i % 4 == 0 then
            card[i] = { stat = "manual", label = "Manual", target = 1 }
            progress[i] = 0
        end
    end
    return render({ players = { { progress = progress } }, card = card, me = 0, mode = "coop", owners = {}, online = true })
end)
