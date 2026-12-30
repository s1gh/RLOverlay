-- Only the game clock spends combo time. Replays and countdowns cost nothing.
local window = 20
-- Each position is a streak count. Keep the final treatment above ×20.
local tiers = {
    [0] = {"READY", "idle", 0},
    {"IGNITION", "base", 0},
    {"DOUBLE TAP", "base", 0},
    {"TRIFECTA", "glow", 0},
    {"RAMPAGE", "fire", 1},
    {"UNREAL", "flare", 1},
    {"NO MERCY", "blaze", 2},
    {"FORFEIT INCOMING", "blaze", 2},
    {"MASSACRE", "crimson", 3},
    {"ROAD RAGE", "crimson", 3},
    {"BLACKLISTED", "nova", 3},
    {"MENACE", "whitehot", 3},
    {"TOXIC", "acid", 3},
    {"BAD OMEN", "venom", 3},
    {"NEMESIS", "storm", 3},
    {"VENDETTA", "arc", 3},
    {"UNHINGED", "warning", 3},
    {"CALAMITY", "danger", 3},
    {"ANNIHILATION", "meltdown", 3},
    {"EXTINCTION", "critical", 3},
    {"WAR CRIME", "finale", 4}
}

local function tierFor(count)
    return tiers[math.min(count, #tiers)]
end

local matchId, seconds, overtime
local total, combo, remaining, last = 0, 0, 0, ""

local function best()
    local id = rl.player_id()
    return id and rl.store.get(id .. "/best") or 0
end

local function meter()
    return {
        fill=math.max(0, remaining) / window,
        drainMs=seconds and window * 1000 or 0,
        state=tierFor(combo)[2]
    }
end

local function render()
    local tier, record = tierFor(combo), best()
    local word, heat, impact = tier[1], tier[2], tier[3]
    return {
        total=total, last=rl.player_id() and last or "Select your account",
        best={text=string.format("BEST   ×%d", record), state=tierFor(record)[2]},
        bolts={visible=combo == 14 or combo == 15},
        hazard={visible=combo >= 16 and combo < 20},
        finale={visible=combo >= 20},
        aura={state=heat},
        combo={text="×"..combo, state=heat, impact=impact},
        rank={text=word, state=combo == 7 and "long" or heat},
        meter=meter()
    }
end

local function reset()
    total, combo, remaining, last = 0, 0, 0, ""
    matchId, seconds, overtime = nil, nil, nil
    return render()
end
rl.on("Preview", function()
    total, combo, remaining, last = 12, 8, window, "River"
    local id = rl.player_id()
    if id then rl.store.set(id .. "/best", 10) end
    return render()
end)

rl.on("IdentityChanged", reset)
rl.on("Disconnected", reset)
rl.on("MatchDestroyed", reset)
rl.on("MatchCreated", reset)
rl.on("MatchEnded", function()
    combo, remaining = 0, 0
    return render()
end)

local function playable(phase)
    return phase == "live" or phase == "unknown"
end

rl.on("MatchPhaseChanged", function(e)
    -- Freeze at the displayed level, even between consecutive clock packets.
    if remaining > 0 and seconds then
        return {meter={drainMs=playable(e.phase) and window * 1000 or 0}}
    end
end)

rl.on("StateUpdated", function(m)
    local fresh = m.matchId ~= matchId or seconds == nil
    if m.matchId ~= matchId then reset() end
    matchId = m.matchId
    local elapsed = 0
    if seconds and m.seconds and overtime == m.isOvertime and not m.isReplay and playable(m.phase) then
        elapsed = m.isOvertime and m.seconds - seconds or seconds - m.seconds
    end
    seconds, overtime = m.seconds, m.isOvertime
    if fresh then return render() end
    if combo == 0 or elapsed <= 0 then return end
    -- Keep the finished tier visible for one more playable second.
    remaining = remaining - elapsed
    if remaining <= -1 then
        combo = 0
        return render()
    end
    return {meter=meter()}
end)

rl.on("PlayerDemolished", function(e)
    local id, victim = rl.player_id(), e.victim
    if not id or not e.attacker.isMe or not victim or victim.isMe then return end
    local phase = rl.match().phase
    if not playable(phase) then return end
    if e.matchId and matchId ~= e.matchId then
        reset()
        matchId = e.matchId
    end
    total, combo, remaining = total + 1, remaining > 0 and combo + 1 or 1, window
    last = victim.name or "Unknown"
    if combo > best() then rl.store.set(id .. "/best", combo) end
    local key = id .. "/total"
    rl.store.set(key, (rl.store.get(key) or 0) + 1)
    if victim.id then
        key = id .. "/rival/" .. victim.id
        rl.store.set(key, (rl.store.get(key) or 0) + 1)
    end
    return render()
end)

rl.registerCommand("stats", "Show lifetime demolitions and current rivals", function()
    local id = rl.player_id()
    if not id then return "Select your account with player.select" end
    local result = string.format("%d demolitions   Best ×%d", rl.store.get(id .. "/total") or 0, best())
    for _, p in ipairs(rl.opponents()) do
        if p.id then
            local count = rl.store.get(id .. "/rival/" .. p.id) or 0
            result = result .. string.format("\n%s   %d", p.name or "Unknown", count)
        end
    end
    return result
end)

local resets = {
    best="Clear your best combo",
    total="Clear your lifetime demolition count",
    all="Clear best, lifetime, per-opponent and current match counts"
}
rl.registerCommand("reset", "Reset best, total or all demolition records", function(args)
    if not resets[args] then return "Use demos.reset best, total or all" end
    local id = rl.player_id()
    if not id then return "Select your account first" end
    if args == "all" then
        rl.store.clearPrefix(id .. "/")
        return "Demolition records cleared", reset()
    end
    rl.store.set(id .. "/" .. args, nil)
    return args == "best" and "Best combo cleared" or "Lifetime count cleared", render()
end, function(args)
    if args == "" then return resets end
end)
