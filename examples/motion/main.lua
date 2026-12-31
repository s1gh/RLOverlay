-- The animation names double as label IDs. No animation loop is needed.
local presets = {
    "pop",
    "slam",
    "shake",
    "bounce",
    "pulse",
    "slideIn",
    "fade",
    "flash",
    "glow",
    "burst",
    "shockwave",
}
local high = false

local function play(name)
    local view = {}
    for i, preset in ipairs(presets) do
        if name == "" or name == preset then
            view[preset] = {
                animation = preset,
                durationMs = 600,
                delayMs = name == "" and preset ~= "slideIn" and (i - 1) * 85 or 0,
            }
        end
    end
    if name == "" or name == "meter" then
        high = not high
        view.meter = { fill = high and 0.8 or 0.2, smoothMs = 600 }
    end
    if not next(view) then
        return "Unknown effect. Press Tab after plugin.motion.play to choose one."
    end
    return view
end

rl.on("Loaded", function()
    return { meter = { fill = 0.2 } }
end)

rl.registerCommand("play", "Play all effects or one by name", play, function()
    local choices = { meter = "Smooth meter" }
    for _, name in ipairs(presets) do
        choices[name] = "Play " .. name
    end
    return choices
end)
