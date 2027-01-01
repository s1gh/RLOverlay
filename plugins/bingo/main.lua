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
        if complete == 4 and missing then chances[missing] = title end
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

local function winningMove(card, chances)
    for i, square in ipairs(card) do
        if chances[i] then
            local name = square.shortLabel or names[square.stat] or square.label
            return (name:gsub("\n", " "))
        end
    end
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
    local duel = room.mode == "versus" and rival ~= nil and not room.winner
    local showRival = duel and room.showActivity ~= false
    local threats = {}
    if rival and not room.winner then
        local _, _, rivalBest, moves = highlights(room, rival)
        danger = rivalBest == threshold
        if showRival then threats = moves end
    end
    local view, count, singleMatch = {}, 0, false

    -- A rival can win on a square we already own, and vice versa.
    -- The stripe and flag are independent of our own progress.
    local function decorate(i, square, n, cell)
        local key = (i - 1) % 5 .. "_" .. ((i - 1) // 5 + 1)
        local mine = n >= square.target
        local theirs = showRival and rival.progress[i] >= square.target
        local partial = duel and n > 0 and not mine
        local flagged = duel and (chances[i] or threats[i]) ~= nil
        -- Leave the full width for longer challenges and numeric counters.
        local wide = false
        if flagged then
            for line in cell.text:gmatch("[^\n]+") do
                if #line > 6 then wide = true end
            end
        end
        view["markRival" .. key] = { visible = theirs, state = "mark", animation = room.claimAlerts and "pop" }
        view["markFlag" .. key] = { visible = flagged and not wide, state = "mark" }
        view["markTop" .. key] = { visible = wide, state = "mark" }
        view["markProgress" .. key] = { visible = partial and not wide, state = flagged and "goldProgress" or "progress",
            fill = partial and n / square.target or nil }
        if not duel then return end
        if flagged then
            if mine then
                cell.state = wide and "heldTop" or "heldPoint"
            else
                cell.state = wide and "duelTop" or "duelPoint"
            end
        elseif mine then
            cell.state = theirs and "shared" or "duelDone"
        elseif theirs then
            cell.state = "theirs"
        else
            cell.state = square.stat == "manual" and "duelManual" or "duelAuto"
        end
    end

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
            if square.singleMatch then
                title = title .. " *"
                singleMatch = true
            end
            text = duel and n >= square.target and title
                or title .. "\n" .. string.format("%d/%d", n, square.target)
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
        decorate(i, square, n, cell)
        view["cell" .. (i - 1)] = cell
    end
    local mode = modes[room.mode]
    local title, style = "BINGO   /   " .. mode, "live"
    local limit = singleMatch and "    ·    * In one match" or ""
    local footer = (room.launcher and "Click blue to claim    ·    Right-click to undo"
        or "Claim blue squares after the match") .. limit
    local score = 0
    if rival then
        for i, square in ipairs(room.card) do
            if rival.progress[i] >= square.target then score = score + 1 end
        end
        footer = rival.name .. "   " .. score .. "/25" .. limit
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
    local alert = not room.winner and room.online and (point or danger)
    local banner = showRival and room.online and #(room.noticeSquares or {}) > 0
    local claim = room.notice or ""
    -- Keep the square readable even when the player's name fills the header.
    if banner and #claim > 32 then
        local square = room.card[room.noticeSquares[1] + 1]
        local name = square.shortLabel or names[square.stat] or square.label
        claim = #room.noticeSquares == 1 and ("Rival claimed " .. name:gsub("\n", " "))
            or ("Rival claimed " .. #room.noticeSquares .. " squares")
    end
    local detail, split = "", false
    if not room.winner and room.online then
        if alert then
            style = point and "point" or "danger"
            title = point and "MATCH POINT" or "RIVAL MATCH POINT"
        end
        if duel then
            if alert then
                local yours = point and winningMove(room.card, chances)
                local other = danger and winningMove(room.card, threats)
                local name = #rival.name > 14 and "Rival" or rival.name
                if yours and other then
                    split = yours ~= other
                    detail = not split and ("You both need " .. yours .. " to win")
                        or ("You need " .. yours .. "   ·   Rival needs " .. other)
                elseif yours then
                    detail = "You need " .. yours .. " to win"
                elseif other then
                    detail = name .. " needs " .. other .. " to win"
                else
                    detail = "Rival match point"
                end
                footer = detail
            else
                detail = "Both players can claim the same square."
                footer = room.launcher and "Counters update automatically. Click to claim the rest." or ""
            end
        elseif alert then
            if point and danger and room.mode == "lockout" then
                title, style = "SUDDEN DEATH", "sudden"
            end
            if rival then
                local status = point and danger and "Last square wins" or danger and "One away" or "Match point"
                footer = rival.name .. "   " .. score .. "/25    ·    " .. status
            else
                footer = "One square away" .. limit
            end
        end
        if room.notice then footer = room.notice
        elseif rival and rival.connected == false then footer = rival.name .. " disconnected" end
    end
    for _, id in ipairs({"duel", "you", "duelTitle", "duelMode"}) do view[id] = { visible = duel } end
    view.yourScore = { visible = duel, text = count, animation = "pop" }
    view.rivalScore = { visible = duel, text = score, animation = "pop" }
    view.rivalName = { visible = duel, text = duel and rival.name or "" }
    local key = duel and room.online and not room.notice and rival.connected ~= false
    local position = footer == "" and "centered" or "raised"
    for _, who in ipairs({"You", "Rival", "Both"}) do
        local visible = key and (who == "You" or showRival)
        view["sample" .. who] = { visible = visible, state = position }
        view["key" .. who] = { visible = visible, state = position }
    end
    view.keyRival.text = duel and rival.name or ""
    view.keyRule = { visible = key and singleMatch, state = position }
    view.keyBand = { visible = key and alert, state = style }
    view.keyFlag = { visible = key and alert }
    view.claimBand = { visible = banner }
    view.claimTitle = { visible = banner, text = claim, animation = "slideIn", durationMs = 180 }
    view.claimDetail = { visible = banner, text = detail }
    view.title = { visible = not duel, text = title, state = style,
        animation = alert and "slam" or "slideIn", durationMs = 330 }
    view.rush = { visible = alert and not duel, animation = "slideIn", durationMs = 280 }
    view.count = { visible = not duel, text = count .. "  /  25" }
    view.keyHelp = { visible = key and footer ~= "", text = footer, state = split and "split" or style }
    view.footer = { visible = not (banner or key), text = footer, state = room.notice and "notice" or style,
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
