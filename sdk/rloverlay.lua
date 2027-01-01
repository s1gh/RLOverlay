---@meta

-- Editor declarations only. RLOverlay installs this API before running main.lua.
---@alias RL.Value string|number|boolean
---@alias RL.Team 0|1
---@alias RL.Mode "unknown"|"menu"|"freeplay"|"training"|"match"|"replay"
---@alias RL.Phase "none"|"unknown"|"lobby"|"countdown"|"live"|"paused"|"replay"|"ended"|"podium"
---@alias RL.Totals {blue: number, orange: number}

---@alias RL.Animation "fade"|"pop"|"slam"|"shake"|"pulse"|"flash"|"slideIn"|"bounce"|"shockwave"|"glow"|"burst"|"embers"

---@class RL.Label
---@field text? string|number
---@field visible? boolean
---@field state? string QSS selector value.
---@field fill? number Fraction from zero to one.
---@field drainMs? number Full meter duration in milliseconds. Zero freezes the meter.
---@field smoothMs? number Interpolate fill changes over up to 1000 ms. A drain takes precedence.
---@field animation? RL.Animation Animate changed values, or trigger directly when sent alone.
---@field durationMs? number Override the preset duration, up to 2000 ms.
---@field delayMs? number Delay the start by up to 1000 ms.

---@alias RL.View table<string, string|number|RL.Label>

---@class RL.Player
---@field id? string Persistent account ID when known.
---@field platform? string Platform prefix of the account ID, e.g. Steam or Epic.
---@field name? string
---@field team? RL.Team
---@field isMe? boolean Absent without a selected account or valid player ID.
---@field isTeammate? boolean
---@field isOpponent? boolean
---@field isBot? boolean
---@field previousMatches? number Prior encounters, excluding this match.
---@field shots? number
---@field goals? number
---@field saves? number
---@field assists? number
---@field touches? number
---@field demos? number
---@field score? number
---@field boost? number Boost percentage. A local 1 followed by omitted values can imply zero.
---@field shortcut? integer Spectator slot.
---@field speed? number Vehicle speed from the last spectator snapshot.
---@field isSupersonic? boolean
---@field isBoosting? boolean
---@field isOnGround? boolean
---@field isOnWall? boolean
---@field isDemolished? boolean

---@class RL.Vector3
---@field x number
---@field y number
---@field z number

---@class RL.Touch
---@field player? RL.Player
---@field speed? number Ball speed resulting from the touch.

---@class RL.Ball
---@field speed? number Speed as reported by the source packet.
---@field previousSpeed? number Speed before a hit.
---@field location? RL.Vector3
---@field lastTouch? RL.Touch
---@field team? RL.Team Last team to touch the ball in a snapshot.

---@class RL.GoalModifiers
---@field AerialGoal? boolean
---@field BackwardsGoal? boolean
---@field BicycleGoal? boolean
---@field LongGoal? boolean
---@field TurtleGoal? boolean
---@field OvertimeGoal? boolean
---@field PoolShot? boolean
---@field HoopsSwishGoal? boolean

---@class RL.Event
---@field matchId? string

---@class RL.Match: RL.Event
---@field mode RL.Mode Detected activity. A known goal replay stays in match mode.
---@field playlistId? integer Raw Game.PlaylistId when available.
---@field phase RL.Phase
---@field seconds? number Counts up in overtime. MatchChanged rounds down to whole seconds.
---@field isOvertime? boolean
---@field isReplay? boolean Replay flag excluding post-match highlights.
---@field isOnTeam? boolean Last live blue or orange assignment. Absent without a selected player.
---@field isSpectating boolean Spectator view detected in a live match, including its goal replays.
---@field isSavedReplay boolean True when watching a saved replay file.
---@field winner? RL.Team Winning team index when the game reports a unique winning team name.
---@field score? RL.Totals

---@class RL.Snapshot: RL.Match
---@field ball RL.Ball

---@class RL.MatchResult
---@field matchId string
---@field winner RL.Team
---@field won boolean

---@class RL.Display
---@field name string
---@field width number Logical pixels.
---@field height number Logical pixels.
---@field x number
---@field y number
---@field physicalWidth number
---@field physicalHeight number
---@field scale number
---@field hz number

---@class RL.Demolition: RL.Event
---@field attacker RL.Player
---@field victim RL.Player
---@field isSelfDemo? boolean
---@field isTeamDemo? boolean

---@class RL.Goal: RL.Event
---@field scorer? RL.Player
---@field assister? RL.Player
---@field ball RL.Ball
---@field scoringTeam? RL.Team
---@field concedingTeam? RL.Team
---@field modifiers RL.GoalModifiers Matching scorer awards observed within 100 ms of the goal.
---@field roundSeconds? number Duration of the previous round, from GoalTime.
---@field isOvertime? boolean

---@class RL.GoalReplay: RL.Event
---@field goal? RL.Goal

---@class RL.Result: RL.Event
---@field winnerName? string
---@field winner? RL.Team
---@field won? boolean Absent when the local team or winner is unknown.
---@field score? RL.Totals

---@class RL.Shots: RL.Event
---@field blue number
---@field orange number

---@class RL.PhaseChange: RL.Event
---@field phase RL.Phase
---@field previousPhase RL.Phase

---@class RL.ScoreChange: RL.Event
---@field previousScore RL.Totals
---@field score RL.Totals
---@field team? RL.Team Team taking the lead, for LeadChanged.

---@class RL.PlayerEvent: RL.Event
---@field player RL.Player

---@class RL.Award: RL.PlayerEvent
---@field stat string
---@field other? RL.Player

---@class RL.Shot: RL.Award
---@field ball? RL.Ball Most recent matching hit, when available.

---@class RL.Save: RL.Award
---@field shot? RL.Shot Recent opposing shot, when available.

---@class RL.Assist: RL.Award
---@field goal? RL.Goal

---@class RL.Hit: RL.PlayerEvent
---@field ball RL.Ball

---@class RL.BallHit: RL.Event
---@field players RL.Player[]
---@field ball RL.Ball

---@class RL.BallTouch: RL.PlayerEvent
---@field amount integer Credited touches since the previous player snapshot.

---@class RL.Clock: RL.Event
---@field seconds? number
---@field isOvertime? boolean

---@class RL.PlayerStats: RL.PlayerEvent
---@field delta table<"score"|"goals"|"assists"|"shots"|"saves"|"touches"|"demos", number>

---@class RL.BoostPickup: RL.PlayerEvent
---@field location? RL.Vector3
---@field amount? number
---@field type? string BoostType_Pad or BoostType_Pill.

---@class RL.BoostChange: RL.PlayerEvent
---@field amount number Positive net change between samples.

---@class RL.Possession: RL.Event
---@field team RL.Team
---@field previousTeam RL.Team
---@field touch? RL.Hit

---@class RL.Crossbar: RL.Event
---@field ball RL.Ball
---@field impactForce? number

---@class RL.Replay: RL.Event
---@field fileName? string
---@field date? string

---@class RLOverlay
rl = {}

---@class RL.Raw
rl.raw = {}

---@class RL.Store
rl.store = {}

---Write to F2 with the plugin ID. In developer mode also writes to stderr.
---@param ... any
function rl.log(...) end

---Inspect values in developer mode only. Tables are bounded and cycle-safe.
---@param ... any
function rl.debug(...) end

---Write a warning without interrupting the callback.
---@param ... any
function rl.warn(...) end

---Write an error message without raising a Lua error.
---@param ... any
function rl.error(...) end

---Subscribe at startup. Return changed labels or nothing.
---Use MatchChanged for a whole-second clock and StateUpdated for every snapshot.
---@overload fun(name: "MatchResult", callback: fun(event: RL.MatchResult): RL.View?)
---@overload fun(name: "StateUpdated"|"OvertimeStarted", callback: fun(event: RL.Snapshot): RL.View?)
---@overload fun(name: "BingoState", callback: fun(event: table): RL.View?)
---@overload fun(name: "MatchChanged"|"Preview", callback: fun(event: RL.Match): RL.View?)
---@overload fun(name: "PlayerDemolished", callback: fun(event: RL.Demolition): RL.View?)
---@overload fun(name: "MatchEnded", callback: fun(event: RL.Result): RL.View?)
---@overload fun(name: "TeamShotsChanged", callback: fun(event: RL.Shots): RL.View?)
---@overload fun(name: "PlayerJoined"|"PlayerLeft"|"OpponentEncountered"|"PlayerRespawned"|"BoostFull"|"BoostDepleted", callback: fun(event: RL.PlayerEvent): RL.View?)
---@overload fun(name: "GoalScored"|"FirstGoal", callback: fun(event: RL.Goal): RL.View?)
---@overload fun(name: "TeamScoreChanged"|"LeadChanged"|"ScoreEqualized", callback: fun(event: RL.ScoreChange): RL.View?)
---@overload fun(name: "MatchPhaseChanged", callback: fun(event: RL.PhaseChange): RL.View?)
---@overload fun(name: "PlayerStatsChanged", callback: fun(event: RL.PlayerStats): RL.View?)
---@overload fun(name: "ClockUpdated", callback: fun(event: RL.Clock): RL.View?)
---@overload fun(name: "BallTouch", callback: fun(event: RL.BallTouch): RL.View?)
---@overload fun(name: "BallHit"|"FirstTouch", callback: fun(event: RL.BallHit): RL.View?)
---@overload fun(name: "BoostPickedUp", callback: fun(event: RL.BoostPickup): RL.View?)
---@overload fun(name: "BoostGained"|"BoostConsumed", callback: fun(event: RL.BoostChange): RL.View?)
---@overload fun(name: "PossessionChanged", callback: fun(event: RL.Possession): RL.View?)
---@overload fun(name: "CrossbarHit"|"CrossbarContact", callback: fun(event: RL.Crossbar): RL.View?)
---@overload fun(name: "ReplayCreated", callback: fun(event: RL.Replay): RL.View?)
---@overload fun(name: "IdentityChanged"|"HistoryReset", callback: fun(event: {id: string}): RL.View?)
---@overload fun(name: "SettingsChanged", callback: fun(event: table<string, RL.Value>): RL.View?)
---@overload fun(name: "Shot", callback: fun(event: RL.Shot): RL.View?)
---@overload fun(name: "Save"|"EpicSave", callback: fun(event: RL.Save): RL.View?)
---@overload fun(name: "Assist", callback: fun(event: RL.Assist): RL.View?)
---@overload fun(name: "GoalReplayStarted", callback: fun(event: RL.GoalReplay): RL.View?)
---@overload fun(name: "StatAwarded"|"Goal"|"Win"|"Center"|"Clear"|"BicycleHit"|"FlipReset"|"HatTrick"|"AerialGoal"|"BackwardsGoal"|"BicycleGoal"|"LongGoal"|"TurtleGoal"|"OvertimeGoal"|"PoolShot"|"HoopsSwishGoal"|"OwnGoal"|"MVP"|"Playmaker"|"Savior"|"HighFive"|"LowFive", callback: fun(event: RL.Award): RL.View?)
---@overload fun(name: "Loaded"|"MatchReset"|"Connected"|"Disconnected"|"OpponentsChanged"|"RosterChanged"|"MatchCreated"|"MatchStarted"|"MatchDestroyed"|"MatchPaused"|"MatchResumed"|"CountdownStarted"|"RoundStarted"|"GoalReplayWillEnd"|"GoalReplayEnded"|"PodiumStarted"|"MatchAbandoned", callback: fun(event: RL.Event): RL.View?)
function rl.on(name, callback) end

---@class RL.RawPlayer
---@field PrimaryId? string
---@field Name? string
---@field TeamNum? integer
---@field Shortcut? integer
---@field Shots? number
---@field Goals? number
---@field Saves? number
---@field Assists? number
---@field Touches? number
---@field Demos? number
---@field Score? number
---@field Boost? number
---@field bBot? boolean
---@field Speed? number
---@field bHasCar? boolean
---@field bSupersonic? boolean
---@field bBoosting? boolean
---@field bOnGround? boolean
---@field bOnWall? boolean
---@field bDemolished? boolean
---@field [string] any

---@class RL.RawGame
---@field Ball? {Speed: number?, TeamNum: integer?} Unconverted Game.Ball fields.
---@field TimeSeconds? number
---@field bOvertime? boolean
---@field bReplay? boolean
---@field bHasWinner? boolean
---@field PlaylistId? integer
---@field Winner? string
---@field Teams? {TeamNum: integer, Score: number, Name: string?}[]
---@field [string] any

---@class RL.RawState
---@field MatchGuid? string
---@field Game? RL.RawGame
---@field Players? RL.RawPlayer[]
---@field [string] any

---@alias RL.RawEvent
---| "UpdateState"
---| "BallHit"
---| "BoostPickup"
---| "ClockUpdatedSeconds"
---| "CountdownBegin"
---| "CrossbarHit"
---| "GoalReplayEnd"
---| "GoalReplayStart"
---| "GoalReplayWillEnd"
---| "GoalScored"
---| "MatchCreated"
---| "MatchDestroyed"
---| "MatchEnded"
---| "MatchInitialized"
---| "MatchPaused"
---| "MatchUnpaused"
---| "PlayerJoined"
---| "PlayerLeft"
---| "PodiumStart"
---| "ReplayCreated"
---| "RoundStarted"
---| "StatfeedEvent"

---Subscribe to the original Stats API packet data before normalization.
---@overload fun(name: "UpdateState", callback: fun(data: RL.RawState): RL.View?)
---@param name RL.RawEvent
---@param callback fun(data: table<string, any>): RL.View?
function rl.raw.on(name, callback) end

---Latest unmodified UpdateState data, if available.
---@return RL.RawState?
function rl.raw.state() end

---Optional extra filter registered once at startup. Return a boolean.
---Prefer plugin.json visibility for match, goalReplay, postMatch, freeplay,
---training and savedReplay. spectator also permits viewing enabled match
---contexts off-team. Omitted keys default to false when visibility is present.
---Without that object all contexts default to allowed. Players can override
---context defaults in Settings. This rule must still return true to show
---the widget. Hidden widgets still receive events.
---See docs/plugins/visibility.md and examples/starter/plugin.json.
---@param rule fun(match: RL.Match): boolean
function rl.visibleWhen(rule) end

---Read the latest cached match snapshot.
---@return RL.Match
function rl.match() end

---@class RL.RecentGoal
---@field seconds number Match clock when the goal was observed.
---@field isOvertime? boolean
---@field scoringTeam? RL.Team
---@field name? string Scorer display name.
---@field speed? number Ball speed in km/h.

---Up to 32 observed goals in the current match, oldest first.
---@return RL.RecentGoal[]
function rl.recent_goals() end

---Return the selected account ID, even outside a match.
---@return string?
function rl.player_id() end

---Return the selected player when present in the current roster.
---@return RL.Player?
function rl.me() end

---Return the cached roster, including bots.
---@return RL.Player[]
function rl.players() end

---Return players identified as opponents of the selected account.
---@return RL.Player[]
function rl.opponents() end

---Return teammates excluding the selected player.
---@return RL.Player[]
function rl.teammates() end

---Return the current overlay monitor and scale.
---@return RL.Display
function rl.display() end

---Read a setting declared in plugin.json.
---@param key string
---@return RL.Value
function rl.setting(key) end

---Read this plugin's stored value. Missing keys return nil.
---@param key string
---@return RL.Value?
function rl.store.get(key) end

---Save a scalar, or pass nil to remove the key.
---@param key string
---@param value RL.Value?
function rl.store.set(key, value) end

---Remove stored keys starting with a nonempty prefix.
---@param prefix string
---@return integer removed
function rl.store.clearPrefix(prefix) end

---Account-specific persistent keys. Reads return nil without a selection.
rl.store.player = {}
---@param key string
---@return RL.Value?
function rl.store.player.get(key) end
---@param key string
---@param value RL.Value?
function rl.store.player.set(key, value) end
---@param prefix string
---@return integer removed
function rl.store.player.clearPrefix(prefix) end
---@return integer removed
function rl.store.player.clear() end

---Values scoped to the current match, never written to disk.
rl.store.match = {}
---@param key string
---@return RL.Value?
function rl.store.match.get(key) end
---@param key string
---@param value RL.Value?
function rl.store.match.set(key, value) end
---@param prefix string
---@return integer removed
function rl.store.match.clearPrefix(prefix) end

---Values scoped to the current session, never written to disk.
rl.store.session = {}
---@param key string
---@return RL.Value?
function rl.store.session.get(key) end
---@param key string
---@param value RL.Value?
function rl.store.session.set(key, value) end
---@param prefix string
---@return integer removed
function rl.store.session.clearPrefix(prefix) end

---After registering a command, return a prompt for destructive arguments or nil.
---@param name string
---@param callback fun(args: string): string?
function rl.confirmCommand(name, callback) end

---@alias RL.CommandHandler fun(args: string): string|RL.View|nil, RL.View?

---Register a console command. The host exposes it as plugin.<id>.<name>.
---@param name string
---@param help string
---@param callback RL.CommandHandler
---@param complete? fun(args: string): table<string, string>?
---@param resetButtons? string|table<string, string> Saved data button label for reset, or labels keyed by argument.
function rl.registerCommand(name, help, callback, complete, resetButtons) end

---@alias RL.Perspective "Fly"|"SoftAttach"|"HardAttach"|"PlayerView"|"AutoCam"|"Camera_Director"

---@class RL.Camera
---@field Focus? string "Ball" or a numeric player shortcut.
---@field Perspective? RL.Perspective

---Queue a game command from a handler in an explicitly allowed live plugin.
---Success means the packet was queued. The game decides whether it applies.
---@overload fun(name: "ChangePOV", args: RL.Camera): boolean, string
---@overload fun(name: "LoadReplay", args: {FileName?: string, Path?: string}): boolean, string
---@overload fun(name: "SeekReplay", args: {Frame?: integer, TimeSeconds?: number}): boolean, string
---@overload fun(name: "SetGameSpeed", args: {Speed: number}): boolean, string
---@overload fun(name: "SetHUDVisibility", args: {bVisible: boolean}): boolean, string
---@overload fun(name: "SetMatchPaused", args: {bPaused: boolean}): boolean, string
---@param name "ChangePOV"|"LoadReplay"|"SeekReplay"|"SetGameSpeed"|"SetHUDVisibility"|"SetMatchPaused"
---@param args table<string, RL.Value>
---@return boolean success
---@return string error Empty on success.
function rl.command(name, args) end
