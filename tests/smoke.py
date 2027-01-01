"""Offline tests using the same JSON decoder, plugins, and widgets as live mode."""

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def run(*args, expected=0, preview=True):
    if "--layout-file" not in args:
        args = ("--layout-file", tmp / "defaults" / "layouts.json", *args)
    if preview:
        args = ("--preview", *args)
    proc = subprocess.run(
        [sys.argv[1], *args],
        capture_output=True,
        env=dict(os.environ, QT_QPA_PLATFORM="offscreen"),
        timeout=6,
        # Qt writes diagnostics using the Windows system code page.
        text=True,
        encoding="mbcs" if sys.platform == "win32" else None,
    )
    assert proc.returncode == expected, proc.stderr
    return proc.stderr


with tempfile.TemporaryDirectory() as folder:
    tmp = Path(folder)
    (tmp / "defaults").mkdir()
    for flag in ("--console", "--edit", "--settings"):
        metrics = tmp / "unfocused.json"
        run("--mode", "demo", flag, "--duration", "120", "--diagnostics", metrics, preview=False)
        hidden = json.loads(metrics.read_text())
        assert not any(hidden[key] for key in ("visible", "console_visible", "editing", "settings_visible"))
        assert all(p["paints"] == 0 for p in hidden["plugins"].values())
    run("--mode", "demo", "--settings", "--duration", "150", "--diagnostics", metrics)
    panel = json.loads(metrics.read_text())
    assert panel["settings_visible"] and not panel["console_visible"] and not panel["editing"]
    assert not (tmp / "defaults" / "plugins-preview.json").exists()
    png = tmp / "preview.png"
    report = run("--mode", "static", "--duration", "450", "--snapshot", png)
    assert png.stat().st_size > 1000, "Empty preview"
    assert "scoreboard updates=1" in report and "shots updates=" not in report, report
    assert max(map(int, re.findall(r"paints=(\d+)", report))) <= 4, report

    # Opt in for the two-widget replay and visibility tests.
    root = Path("plugins").resolve().as_posix()
    shots_on = {"shots": {"enabled": True}}
    (tmp / "defaults" / "plugins-preview.json").write_text(
        json.dumps({root: shots_on, (tmp / "plugins").as_posix(): shots_on})
    )
    feed = tmp / "events.jsonl"
    state = {
        "Event": "UpdateState",
        "Data": {
            "Game": {
                "TimeSeconds": 131,
                "Teams": [{"TeamNum": 1, "Score": 3}, {"TeamNum": 0, "Score": 2}],
            },
            "Players": [{"TeamNum": 1, "Shots": 7}, {"TeamNum": 0, "Shots": 5}],
        },
    }
    first = json.dumps(state)
    state["Data"]["Game"]["TimeSeconds"] -= 1
    feed.write_text((first + "\n") * 30 + "bad\n" + json.dumps(state) + "\n")
    report = run("--replay", feed, "--no-motion", "--diagnostics", metrics)
    widgets = json.loads(metrics.read_text())["plugins"]
    # One Loaded, two MatchChanged and one TeamShotsChanged despite 30 identical frames.
    assert widgets["scoreboard"]["callbacks"] == 4 and widgets["shots"]["callbacks"] == 1, widgets
    assert "packets=31 invalid=1" in report, report
    assert "scoreboard updates=2" in report and "shots updates=1" in report, report
    feed.write_text(first + '\n{"Event":"MatchDestroyed","Data":{}}\n')
    report = run("--replay", feed, "--diagnostics", metrics)
    history = json.loads(metrics.read_text())["hud_history"]
    assert "shots shown" in history[0] and "shots hidden" in history[-1], history
    assert "MatchDestroyed" in history[-1], history
    assert "scoreboard updates=2" in report and "shots updates=2" in report, report

    plugins = tmp / "plugins"
    shutil.copytree("plugins", plugins)
    script = plugins / "scoreboard/main.lua"
    # Replay-only widget still receives updates while hidden.
    script.write_text("""
local ticks = 0
rl.on("StateUpdated", function() ticks = ticks + 1 end)
rl.visibleWhen(function(m)
    if m.phase == "replay" then
        assert(ticks == 2)
        return not m.isSavedReplay
    end
    return false
end)
""")
    packets = [first, first]
    for event, shown, shots in [
        ("GoalReplayStart", True, True),
        ("GoalReplayEnd", False, True),
        ("RoundStarted", False, True),
        ("MatchPaused", False, True),
        ("MatchUnpaused", False, True),
        ("MatchDestroyed", False, False),
        ("ReplayCreated", False, False),
    ]:
        packets.append(json.dumps(dict(Event=event, Data={})))
        feed.write_text("\n".join(packets))
        run("--plugins", plugins, "--replay", feed, "--diagnostics", metrics)
        widgets = json.loads(metrics.read_text())["plugins"]
        assert not widgets["scoreboard"]["error"], widgets
        assert widgets["scoreboard"]["visibleInMatch"] == shown, widgets
        assert widgets["shots"]["visibleInMatch"] == shots, widgets
    script.write_text("rl.visibleWhen(function() return nil end)")
    report = run("--plugins", plugins, "--mode", "static", "--duration", "100")
    assert "must return a boolean" in report, report
    script.write_text("rl.on('StateUpdated', function() while true do end end)")
    report = run("--plugins", plugins, "--mode", "static", "--duration", "100")
    assert "Instruction limit" in report and "shots updates=1" in report, report
    script.write_text("return invalid syntax")
    assert "shots updates=" in run("--plugins", plugins, "--mode", "demo", "--duration", "100")
    run("--mode", "demo", "--duration", "1150", "--console")
    run("--mode", "listener", "--duration", "100", "--plugins", "missing")

    events = """UpdateState BallHit BoostPickup ClockUpdatedSeconds CountdownBegin
    CrossbarHit GoalReplayEnd GoalReplayStart GoalReplayWillEnd GoalScored
    MatchCreated MatchDestroyed MatchEnded MatchInitialized MatchPaused MatchUnpaused
    PlayerJoined PlayerLeft PodiumStart ReplayCreated RoundStarted StatfeedEvent""".split()
    script.write_text(
        """
local total = 0
for _, event in ipairs({%s}) do
    rl.raw.on(event, function(data)
        assert(data.seq == total + 1)
        total = total + 1
        return {clock=total}
    end)
end
rl.on("GoalScored", function(data)
    assert(rl.player_id() == "Steam|123|0")
    assert(rl.me().name == "Blue")
    assert(data.scorer.isMe and data.scorer.id == rl.me().id)
    assert(rl.raw.state().MatchGuid == data.matchId)
    assert(rl.opponents()[1].previousMatches == 0)
    assert(not rl.command("SetMatchPaused", {bPaused=true}))
end)
"""
        % ",".join(map(json.dumps, events))
    )
    packets = []
    for i, event in enumerate(events, 1):
        data = {"seq": i, "MatchGuid": "test"}
        if event == "UpdateState":
            data["Players"] = [
                {"Name": "Blue", "PrimaryId": "Steam|123|0", "TeamNum": 0},
                {"Name": "Orange", "PrimaryId": "Epic|456|0", "TeamNum": 1},
            ]
        if event == "GoalScored":
            data["Scorer"] = {"Name": "Blue", "TeamNum": 0}
        packets.append(json.dumps({"event": event.lower(), "data": json.dumps(data)}))
    feed.write_text("\n".join(packets))
    report = run("--plugins", plugins, "--replay", feed, "--player-id", "Steam|123|0")
    assert "scoreboard updates=22" in report and "invalid=0" in report, report

    # Exercise enriched payloads across the actual packet decoder and Lua bridge.
    script.write_text("""
local first = 0
rl.on("MatchPhaseChanged", function(event)
    assert(event.phase == rl.match().phase and event.previousPhase ~= event.phase)
end)
rl.on("FirstGoal", function(event)
    assert(event.scorer.isMe and rl.match().phase == "live")
    first = first + 1
end)
rl.on("GoalScored", function(goal)
    assert(goal.scorer.isMe and goal.lastTouch.isOpponent)
    assert(rl.match().score.blue == 0)
    return {clock="goal"}
end)
rl.on("TeamScoreChanged", function(event)
    assert(event.score.blue == 1 and rl.match().score.blue == 1)
end)
rl.on("StatAwarded", function()
    error("Dedicated award was also sent to the fallback")
end)
rl.on("AerialGoal", function(event)
    assert(event.stat == "AerialGoal" and event.player.isMe and event.matchId == "one")
    return {clock="aerial"}
end)
rl.on("MatchEnded", function(event)
    assert(first == 1 and rl.match().phase == "ended")
    assert(event.won and event.winner == 0 and event.score.blue == 1)
    return {clock="win"}
end)
""")
    blue = {"Name": "Blue", "PrimaryId": "Steam|123|0", "TeamNum": 0}
    orange = {"Name": "Orange", "PrimaryId": "Epic|456|0", "TeamNum": 1}

    def snapshot(points):
        return {
            "Players": [blue, orange],
            "Game": {"Teams": [{"TeamNum": 0, "Score": points}, {"TeamNum": 1, "Score": 0}]},
        }

    sequence = [
        ("MatchInitialized", {}),
        ("RoundStarted", {}),
        ("UpdateState", snapshot(0)),
        ("BallHit", {"Players": [blue], "Ball": {"PostHitSpeed": 54}}),
        ("StatfeedEvent", {"EventName": "Shot", "MainTarget": blue}),
        ("StatfeedEvent", {"EventName": "AerialGoal", "MainTarget": blue}),
        ("GoalScored", {"Scorer": blue, "BallLastTouch": {"Player": orange}}),
        ("UpdateState", snapshot(1)),
        ("MatchEnded", {"WinnerTeamNum": 0}),
        ("MatchEnded", {"WinnerTeamNum": 0}),
    ]
    feed.write_text(
        "\n".join(json.dumps({"Event": name, "Data": dict(data, MatchGuid="one")}) for name, data in sequence)
    )
    report = run("--plugins", plugins, "--replay", feed, "--player-id", "Steam|123|0")
    assert "scoreboard updates=3" in report and "assertion failed" not in report, report

    # A reopened match is still one result in the optional session plugin.
    sequence += [("MatchDestroyed", {}), ("UpdateState", snapshot(1)), ("MatchEnded", {"WinnerTeamNum": 0})]
    packets = [dict(Event=name, Data=dict(data, MatchGuid="one")) for name, data in sequence]
    for guid, winner in [("two", 0), ("three", 1)]:
        packets.append(dict(Event="UpdateState", Data=dict(snapshot(1), MatchGuid=guid)))
        packets.append(dict(Event="MatchEnded", Data=dict(MatchGuid=guid, WinnerTeamNum=winner)))
    feed.write_text("\n".join(map(json.dumps, packets)))
    prefs = tmp / "plugins-preview.json"
    # QDir uses forward slashes for config keys on every platform.
    root = Path("plugins").resolve().as_posix()
    prefs.write_text(json.dumps({root: {"session": {"enabled": True}}}))
    report = run("--layout-file", tmp / "layouts.json", "--replay", feed, "--player-id", "Steam|123|0")
    assert "session updates=4" in report and "error:" not in report, report
    assert "storage" not in json.loads(prefs.read_text())[root]["session"]
    prefs.write_text(json.dumps({root: {"session": {"enabled": True, "settings": {"keepResults": True}}}}))
    run("--layout-file", tmp / "layouts.json", "--replay", feed, "--player-id", "Steam|123|0")
    assert json.loads(prefs.read_text())[root]["session"]["storage"]["Steam|123|0/results"] == "Wone\nWtwo\nLthree\n"
    # Once effects settle, the exact same labels should appear in both profiles.
    demo = dict(
        Event="StatfeedEvent", Data=dict(MatchGuid="one", EventName="Demolish", MainTarget=blue, SecondaryTarget=orange)
    )
    feed.write_text("\n".join(map(json.dumps, packets[:3] + [demo] * 5)))
    for mode in ("balanced", "competitive"):
        prefs.write_text(json.dumps({root: {"demos": {"enabled": True}}}))
        report = run(
            "--layout-file",
            tmp / "layouts.json",
            "--profile",
            mode,
            "--replay",
            feed,
            "--player-id",
            "Steam|123|0",
            "--snapshot",
            tmp / (mode + ".png"),
        )
        assert "demos updates=6" in report and "error:" not in report, report
    assert (tmp / "balanced.png").read_bytes() == (tmp / "competitive.png").read_bytes()
    prefs.unlink()

    # A valid but moderately expensive handler must not exhaust a lifetime budget.
    script.write_text("""
rl.on("StateUpdated", function(data)
    local n = 0
    for i = 1, 5000 do n = n + i end
    return {clock=n}
end)
""")
    metrics = tmp / "metrics.json"
    run(
        "--plugins",
        plugins,
        "--simulate-hz",
        "120",
        "--warmup",
        "100",
        "--duration",
        "700",
        "--diagnostics",
        metrics,
    )
    report = json.loads(metrics.read_text())
    assert report["ticks"] > 12 and not report["plugins"]["scoreboard"]["error"], report
    assert report["dispatch"]["samples"] == report["ticks"], report
    assert report["decode"]["p99_ms"] <= report["decode"]["max_ms"], report
    run("--simulate-hz", "121", expected=2)
    run("--simulate-motion", expected=2)

    # A visible demolition counter alone does not exercise its effects.
    prefs.write_text(json.dumps({root: {"demos": {"enabled": True}}}))
    run(
        "--layout-file", tmp / "layouts.json",
        "--player-id", "Steam|123|0",
        "--simulate-hz", "120",
        "--simulate-motion",
        "--profile", "balanced",
        "--warmup", "100",
        "--duration", "1500",
        "--diagnostics", metrics,
    )
    demo = json.loads(metrics.read_text())["plugins"]["demos"]
    assert demo["animations"] > 0 and demo["paints"] > 0, demo
    prefs.write_text(json.dumps({root: shots_on}))

    layout = tmp / "layouts.json"
    layout.write_text(
        json.dumps(
            {
                "version": 1,
                "profile": "quality",
                "/default": {"shots": {"hidden": True}, "scoreboard": {"x": 1, "y": 1, "scale": 1.5}},
            }
        )
    )
    run(
        "--mode",
        "demo",
        "--layout-file",
        layout,
        "--diagnostics",
        metrics,
        "--duration",
        "150",
        "--snapshot",
        png,
    )
    m = json.loads(metrics.read_text())
    score = m["plugins"]["scoreboard"]
    assert m["profile"] == "quality" and m["plugins"]["shots"]["hidden"], m
    screen = m["screens"][0]
    # Offscreen Qt can expose an 800px display, narrower than the 1.5x HUD.
    width = min(1014, screen["width"])
    assert score["width"] == width and abs(score["height"] - width * 131 / 676) <= 1, score
    assert score["x"] + width == screen["width"]
    assert score["y"] + score["height"] == screen["height"]
    assert png.stat().st_size > 1000

    if sys.platform.startswith("linux"):
        import signal
        import time

        layout.unlink()
        proc = subprocess.Popen(
            [
                sys.argv[1],
                "--preview",
                "--mode",
                "demo",
                "--edit",
                "--duration",
                "1300",
                "--layout-file",
                layout,
                "--diagnostics",
                metrics,
            ],
            env=dict(os.environ, QT_QPA_PLATFORM="offscreen"),
        )
        time.sleep(0.55)
        proc.send_signal(signal.SIGRTMIN)
        assert proc.wait(timeout=5) == 0
        assert json.loads(layout.read_text())["/default"]["scoreboard"]["scale"] == 1
        assert json.loads(metrics.read_text())["visible"]
