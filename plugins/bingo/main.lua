local modes = { solo = "SOLO", coop = "CO-OP", versus = "VERSUS", lockout = "LOCKOUT" }
local names = {
    goals = "Goals", assists = "Assists", saves = "Saves", shots = "Shots",
    demos = "Demos", wins = "Wins", otWins = "OT win", score = "Points",
}
-- Use the same lines for match point and the final recap.
local function highlights(room, winner)
    local marked, lines, best, chances = {}, {}, 0, {}
    local function line(first, step, title)
        local complete, missing = 0, nil
        for offset = 0, 4 do
            local i = first + offset * step
            if (winner.progress[i] or 0) >= room.card[i].target then complete = complete + 1 else missing = i end
        end
        best = math.max(best, complete)
        if complete == 4 and missing then chances[missing] = true end
        if complete < 5 then return end
        lines[#lines + 1] = title
        for offset = 0, 4 do marked[first + offset * step] = offset end
    end
    if room.mode == "lockout" then
        local total = 0
        for i = 1, 25 do
            if room.owners[tostring(i - 1)] == winner.id then
                marked[i] = total % 5
                total = total + 1
            end
        end
        if total == 12 then
            for i = 1, 25 do
                if room.owners[tostring(i - 1)] == nil then chances[i] = true end
            end
        end
        return marked, total .. " squares claimed", total, chances
    end
    for i = 1, 5 do
        line(i * 5 - 4, 1, "Row " .. i)
        line(i, 5, "Column " .. i)
    end
    line(1, 6, "Diagonal")
    line(5, 4, "Diagonal")
    return marked, #lines > 1 and (#lines .. " lines") or lines[1] or "Game complete", best, chances
end

local function render(room)
    local me = room.players[room.me + 1]
    local rival = (room.mode == "versus" or room.mode == "lockout") and room.players[2 - room.me]
    local won = room.winner and (not rival or room.winner == me.name)
    local reveal = room.celebrating == true and won == true
    local defeat = room.celebrating == true and not won and not room.impact
    local showing = reveal or defeat
    local marked, result = {}, ""
    if room.winner then marked, result = highlights(room, won and me or rival) end
    local _, _, best, chances = highlights(room, me)
    local threshold = room.mode == "lockout" and 12 or 4
    local point, danger = best == threshold, false
    if rival and not room.winner then
        local _, _, rivalBest = highlights(room, rival)
        danger = rivalBest == threshold
    end
    local view, count = {}, 0
    for i, square in ipairs(room.card) do
        local n = me.progress[i] or 0
        local owner = room.owners[tostring(i - 1)]
        local state = room.winner and "inactive" or "open"
        local text = square.shortLabel or square.label
        if square.stat == "free" then
            text = "FREE"
        elseif square.stat == "manual" then
            if not room.winner and room.online then state = "manual" end
        else
            local title = square.shortLabel or names[square.stat] or square.stat
            if square.singleMatch then title = title .. " *" end
            text = title .. "\n" .. string.format("%d/%d", n, square.target)
        end
        local cell = { text = text, state = state }
        if owner ~= nil and owner ~= room.me then
            cell.state = "locked"
        elseif n >= square.target then
            cell.state = "done"
            count = count + 1
            if not room.winner then cell.animation = "pop" end
        end
        if not room.winner and chances[i] then
            cell.state = state == "manual" and "claimPoint" or "winPoint"
            cell.animation = "flash"
            cell.durationMs = 560
        end
        if marked[i] and not reveal then
            cell.state = won and "win" or "rival"
            if won or room.impact then
                cell.animation = "flash"
                cell.delayMs = 65 * marked[i]
                cell.durationMs = 380
            end
        end
        view["cell" .. (i - 1)] = cell
    end
    local mode = modes[room.mode]
    local title, style = "BINGO   /   " .. mode, "live"
    local footer = room.launcher and "Click blue to claim    ·    Right-click to undo    ·    * One match"
        or "Blue outline: claim after the match    ·    * One match"
    local score = 0
    if rival then
        for i, square in ipairs(room.card) do
            if rival.progress[i] >= square.target then score = score + 1 end
        end
        footer = rival.name .. "   " .. score .. "/25    ·    * One match"
    end
    if room.winner then
        title = won and (room.mode == "coop" and "BINGO!   TEAM WIN" or "BINGO!   YOU WIN") or "DEFEAT"
        style = won and "victor" or "over"
        local winner = room.mode == "coop" and "Your team" or room.winner
        footer = mode .. "    /    " .. result .. "    ·    " .. winner .. " won"
        if room.mode == "coop" and room.rematchVotes and #room.rematchVotes > 0 then
            footer = "Rematch    ·    " .. #room.rematchVotes .. " of " .. #room.players .. " ready    ·    Plugins → Bingo"
        elseif rival and room.rematchBy and room.rematchBy >= 0 then
            footer = room.rematchBy == room.me and "Rematch sent    ·    Waiting for " .. rival.name
                or rival.name .. " wants a rematch    ·    Plugins → Bingo"
        end
    elseif not room.online then
        footer = "Reconnecting…"
    end
    local alert = false
    if not room.winner and room.online then
        if point or danger then
            alert = true
            style = point and "point" or "danger"
            title = point and "MATCH POINT" or "RIVAL MATCH POINT"
            if point and danger and room.mode == "lockout" then
                title, style = "SUDDEN DEATH", "sudden"
            end
            if rival then
                local detail = danger and "One away" or "Match point"
                if point and danger then detail = room.mode == "lockout" and "Last square wins" or "Both one away" end
                footer = footer:gsub("%* One match", detail)
            else
                footer = "One square away    ·    * One match"
            end
        end
        if rival and (room.round or 0) > 1 and not alert then
            footer = rival.name .. "   " .. score .. "/25" ..
                "    ·    Series   " .. me.wins .. " – " .. rival.wins
        end
        if room.notice then footer = room.notice
        elseif rival and rival.connected == false then footer = rival.name .. " disconnected" end
    end
    view.title = { text = title, state = style, animation = alert and "slam" or "slideIn", durationMs = 330 }
    view.rush = { visible = alert, animation = "slideIn", durationMs = 280 }
    view.count = count .. "  /  25"
    view.footer = { text = footer, state = room.notice and "notice" or style,
        animation = room.notice and "slideIn" or "fade", durationMs = 200 }
    view.victory = { visible = reveal, animation = "fade", durationMs = 160 }
    view.cup = { visible = reveal, animation = "burst", durationMs = 780, delayMs = 100 }
    view.defeat = { visible = defeat, animation = "embers", durationMs = 2000 }
    view.shield = { visible = defeat, animation = "slam", durationMs = 370 }
    local medal = mode .. " VICTORY"
    local champion = room.mode == "coop" and "YOUR TEAM WINS" or "YOU WIN"
    local recap = result .. "    ·    " .. count .. " of 25 squares"
    if room.mode == "lockout" then recap = result end
    if defeat then
        medal = mode .. "  /  " .. string.upper(result)
        champion = room.winner .. " wins"
        recap = best == threshold
            and "You were one square away!" or "You claimed " .. count .. " of 25 squares"
    end
    view.medal = { visible = showing, state = style, text = medal, animation = "slideIn", delayMs = 110 }
    view.headline = { visible = showing, state = style, text = defeat and "DEFEAT" or "BINGO!",
        animation = "slam", durationMs = 360 }
    view.champion = { visible = showing, state = style, text = champion, animation = "slideIn", delayMs = 220 }
    view.recap = { visible = showing, text = recap, animation = "slideIn", delayMs = 320 }
    return view
end

rl.on("BingoState", render)
rl.on("Preview", function()
    local card, progress = {}, {}
    -- Offline layout sample. Live challenges always come from the room.
    local sample = {
        {"wins", 2, 1}, {"demos", 2, 2, true}, "Double\ntap", {"shots", 5, 3, true}, "Rule 1",
        {"score", 500, 410, true}, "Double\nwhiff", "Bump\ngoal", {"goals", 3, 2}, "Crossbar",
        "Wall goal", {"assists", 2, 1, true}, {"free", 1, 1}, "Boost\nsteal", "Floor\npinch",
        "Kickoff\ngoal", "Win by\nforfeit", "Flip reset\ngoal", {"saves", 7, 4}, "Open net\nmiss",
        "Get\ndemoed", "Fake a\nrival", "Wave dash", "Keep up\nat 0:00", "Goal\n<20 km/h",
    }
    for i, entry in ipairs(sample) do
        if type(entry) == "string" then
            card[i] = { stat = "manual", label = entry, target = 1 }
            progress[i] = (i == 3 or i == 14 or i == 21) and 1 or 0
        else
            card[i] = { stat = entry[1], target = entry[2], singleMatch = entry[4] }
            progress[i] = entry[3]
        end
    end
    return render({ players = { { progress = progress } }, card = card, me = 0, mode = "coop", owners = {}, online = true })
end)
