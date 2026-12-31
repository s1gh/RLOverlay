-- Only the game clock spends combo time. Replays and countdowns cost nothing.
local window = 20

rl.visibleWhen(function(m)
    return m.mode == "match" and m.phase ~= "lobby" and not m.isSpectating and m.isOnTeam ~= false
end)

-- Each position is a streak count. Keep the final treatment above ×20.
local tiers = {
    [0] = { "READY", "idle" },
    { "IGNITION", "base" },
    { "DOUBLE TAP", "base" },
    { "TRIFECTA", "glow" },
    { "RAMPAGE", "fire", "pop" },
    { "UNREAL", "flare", "pop" },
    { "NO MERCY", "blaze", "bounce" },
    { "FORFEIT INCOMING", "blaze", "bounce" },
    { "MASSACRE", "crimson", "slam" },
    { "ROAD RAGE", "crimson", "slam" },
    { "BLACKLISTED", "nova", "slam" },
    { "MENACE", "whitehot", "slam" },
    { "TOXIC", "acid", "slam" },
    { "BAD OMEN", "venom", "slam" },
    { "NEMESIS", "storm", "slam" },
    { "VENDETTA", "arc", "slam" },
    { "UNHINGED", "warning", "slam" },
    { "CALAMITY", "danger", "slam" },
    { "ANNIHILATION", "meltdown", "slam" },
    { "EXTINCTION", "critical", "slam" },
    { "WAR CRIME", "finale", "shockwave" },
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
        fill = remaining / window,
        -- Keep the last sliver until the game clock confirms expiry.
        drainMs = seconds and remaining > 1 and window * 1000 or 0,
        state = tierFor(combo)[2],
    }
end

local function render(celebrate)
    local tier, record = tierFor(combo), best()
    local word, heat = tier[1], tier[2]
    return {
        total = total,
        last = rl.player_id() and last or "Select your account",
        best = { text = string.format("BEST   ×%d", record), state = tierFor(record)[2] },
        bolts = { visible = combo == 14 or combo == 15 },
        hazard = { visible = combo >= 16 and combo < 20 },
        finale = { visible = combo >= 20, animation = celebrate and "flash" },
        aura = { state = heat },
        skull = celebrate and { animation = combo >= 8 and "shake" or "pop" } or {},
        sparks = celebrate and combo >= 8 and { animation = "burst", delayMs = 60 } or {},
        combo = { text = "×" .. combo, state = heat, animation = celebrate and tier[3] },
        rank = {
            text = word,
            state = combo == 7 and "long" or heat,
            animation = celebrate and "slideIn",
            delayMs = 90,
            durationMs = 200,
        },
        meter = meter(),
    }
end

local function clearMatch()
    total, combo, remaining, last = 0, 0, 0, ""
    matchId, seconds, overtime = nil, nil, nil
end

-- Regulation counts down to zero and overtime counts up from it.
local function gameTime(seconds, overtime)
    if not seconds then
        return nil
    end
    return overtime and seconds or -seconds
end

local function restore(m)
    local id = rl.player_id()
    if not id or not m.matchId or m.matchId == "" then
        return
    end
    local key = id .. "/match/"
    if rl.store.get(key .. "id") ~= m.matchId then
        return
    end
    total = math.floor(rl.store.get(key .. "total") or 0)
    last = rl.store.get(key .. "last") or ""
    local hit = rl.store.get(key .. "time")
    local now = gameTime(m.seconds, m.isOvertime)
    if hit and now and now >= hit and now - hit < window and m.phase ~= "ended" and m.phase ~= "podium" then
        combo = math.floor(rl.store.get(key .. "combo") or 0)
        remaining = window - (now - hit)
    end
end

local function saveMatch(id)
    -- The simulator reuses IDs and starts a fresh streak on reload.
    if not matchId or matchId == "" or matchId:match("^demo%-") then
        return
    end
    local key = id .. "/match/"
    rl.store.set(key .. "id", matchId)
    rl.store.set(key .. "total", total)
    rl.store.set(key .. "last", last)
    rl.store.set(key .. "combo", combo)
    rl.store.set(key .. "time", gameTime(seconds, overtime))
end

local function reset()
    clearMatch()
    return render()
end
rl.on("Preview", function()
    total, combo, remaining, last = 12, 8, window, "River"
    local id = rl.player_id()
    if id then
        rl.store.set(id .. "/best", 10)
    end
    return render(true)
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
    -- Resume on the next clock tick. Phase changes alone can precede kickoff.
    if remaining > 0 and not playable(e.phase) then
        return { meter = { drainMs = 0 } }
    end
end)

rl.on("MatchChanged", function(m)
    if m.isSavedReplay or m.isReplay or m.phase == "replay" then
        return
    end
    if not m.seconds and m.matchId == matchId then
        return
    end
    local fresh = m.matchId ~= matchId or seconds == nil
    if m.matchId ~= matchId then
        clearMatch()
    end
    matchId = m.matchId
    local elapsed = 0
    if seconds and overtime == m.isOvertime and playable(m.phase) then
        elapsed = m.isOvertime and m.seconds - seconds or seconds - m.seconds
    end
    seconds, overtime = m.seconds, m.isOvertime
    if fresh then
        restore(m)
        local patch = render()
        if not playable(m.phase) then
            patch.meter.drainMs = 0
        end
        return patch
    end
    if combo == 0 or elapsed <= 0 then
        return
    end
    remaining = math.max(0, remaining - elapsed)
    if remaining == 0 then
        combo = 0
        return render()
    end
    return { meter = meter() }
end)

local function increment(key)
    rl.store.set(key, (rl.store.get(key) or 0) + 1)
end

rl.on("PlayerDemolished", function(e)
    local id, victim = rl.player_id(), e.victim
    if not id or not e.attacker.isMe or not victim or victim.isMe then
        return
    end
    local phase = rl.match().phase
    if not playable(phase) then
        return
    end
    if e.matchId and matchId ~= e.matchId then
        clearMatch()
        matchId = e.matchId
    end
    total, combo, remaining = total + 1, remaining > 0 and combo + 1 or 1, window
    last = victim.name or "Unknown"
    saveMatch(id)
    if combo > best() then
        rl.store.set(id .. "/best", combo)
    end
    increment(id .. "/total")
    if victim.id then
        increment(id .. "/rival/" .. victim.id)
    end
    return render(true)
end)

rl.registerCommand("stats", "Show lifetime demolitions and current rivals", function()
    local id = rl.player_id()
    if not id then
        return "Select your account with player.select"
    end
    local lifetime = rl.store.get(id .. "/total") or 0
    local noun = lifetime == 1 and "demolition" or "demolitions"
    local result = string.format("%d %s   Best ×%d", lifetime, noun, best())
    for _, p in ipairs(rl.opponents()) do
        if p.id then
            local count = rl.store.get(id .. "/rival/" .. p.id) or 0
            result = result .. string.format("\n%s   %d", p.name or "Unknown", count)
        end
    end
    return result
end)

local resets = {
    best = "Clear your best combo and keep all demolition counts",
    total = "Clear your lifetime total and keep your best combo",
    all = "Clear your best combo, lifetime, per-opponent and match counts",
}
rl.registerCommand("reset", "Reset best, total or all demolition records", function(args)
    if not resets[args] then
        return "Use plugin.demos.reset best, total or all"
    end
    local id = rl.player_id()
    if not id then
        return "Select your account first"
    end
    if args == "all" then
        rl.store.clearPrefix(id .. "/")
        return "Demolition records cleared", reset()
    end
    rl.store.set(id .. "/" .. args, nil)
    return args == "best" and "Best combo cleared" or "Lifetime count cleared", render()
end, function(args)
    if args == "" then
        return resets
    end
end, { best = "Reset best combo", total = "Reset lifetime total", all = "Reset all demo stats" })
