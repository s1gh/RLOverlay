"""Exercise the recorder and report together through the desktop decoder."""

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

tool = Path(__file__).resolve().parents[1] / "tools" / "event_trace.py"


def run(*cmd, expected=0):
    result = subprocess.run(
        cmd, env=dict(os.environ, QT_QPA_PLATFORM="offscreen"), capture_output=True, text=True, timeout=10
    )
    assert result.returncode == expected, (result.stdout, result.stderr)
    return result.stdout + result.stderr


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    feed = root / "feed.jsonl"
    trace = root / "trace.jsonl"
    player = {"Name": "PrivatePlayer", "PrimaryId": "Steam|123|0", "TeamNum": 0}
    award = {"EventName": "AerialGoal", "MainTarget": player}
    packets = []

    def send(event, data=None, guid="private-guid", stringify=False):
        payload = dict(data or {}, MatchGuid=guid)
        packets.append(json.dumps({"Event": event, "Data": json.dumps(payload) if stringify else payload}))

    def tick(replay):
        teams = [{"TeamNum": 0, "Score": 1}, {"TeamNum": 1, "Score": 0}]
        send("UpdateState", {"Game": {"Teams": teams, "bReplay": replay}, "Players": [player]})

    send("MatchInitialized", guid="")
    send("RoundStarted")
    tick(False)
    send("StatfeedEvent", award)
    send("StatfeedEvent", dict(award, MainTarget=dict(player, Name="Different")))
    send("StatfeedEvent", award, stringify=True)
    send("GoalReplayStart")
    tick(True)
    send("StatfeedEvent", award)
    tick(False)
    send("StatfeedEvent", award)
    send("GoalReplayEnd")
    send("StatfeedEvent", {"EventName": "OtherAward", "Type": "PrivateAward"})
    send("MatchDestroyed")
    send("StatfeedEvent", award)
    feed.write_text("\n".join(packets), encoding="utf-8")
    cmd = [sys.argv[1], "--preview", "--layout-file", root / "layouts.json", "--replay", feed, "--record-events"]
    run(*cmd, trace)
    data = trace.read_text(encoding="utf-8")
    assert all(word not in data for word in ("PrivatePlayer", "Steam|", "private-guid", "PrivateAward", "Different"))
    header, *rows = map(json.loads, data.splitlines())
    assert header == {"version": 2, "source": "file"} and len(rows) == len(packets)
    assert rows[3]["fingerprint"] == rows[5]["fingerprint"] != rows[4]["fingerprint"]
    assert rows[8]["emitted"] == [] and rows[10]["emitted"] == []
    assert rows[12]["award"] == "StatAwarded" and rows[12]["stat"] == "OtherAward"
    if os.name != "nt":
        assert trace.stat().st_mode & 0o077 == 0
    report = run(sys.executable, tool, trace, "--timeline", "--window-ms", "30000")
    assert "3 repeated payloads" in report and "MatchStarted previously" in report, report
    assert "emitted during goal replay" not in report and "flag false" in report and "-> filtered" in report
    assert "StatAwarded names: OtherAward=1" in report
    assert "score 1-0" in report and "Source: file" in report
    run(*cmd, trace, expected=2)
    assert trace.read_text(encoding="utf-8") == data
    other = root / "other.jsonl"
    run(*cmd, other)
    second = json.loads(other.read_text(encoding="utf-8").splitlines()[4])
    assert rows[3]["fingerprint"] != second["fingerprint"] and rows[3]["player"] != second["player"]
    # Pin timestamps to test both sides of the comparison window without relying on scheduler timing.
    for i, row in enumerate(rows):
        row["ms"] = i * 100
    other.write_text("\n".join(map(json.dumps, [header, *rows])), encoding="utf-8")
    assert "2 repeated payloads" in run(sys.executable, tool, other, "--window-ms", "200")
    assert "0 repeated payloads" in run(sys.executable, tool, other, "--window-ms", "199")
    with other.open("a", encoding="utf-8") as out:
        out.write('\n{"ms":')
    assert "Invalid trace row at line 17" in run(sys.executable, tool, other, expected=2)

    # A live rollback deserves review. Rewinding during a replay is expected.
    first = rows[2]
    rewind = dict(first, ms=300, score={"blue": 0, "orange": 0})
    for replay in (True, False):
        other.write_text("\n".join(map(json.dumps, [header, first, dict(rewind, replay=replay)])), encoding="utf-8")
        assert ("score decreased" in run(sys.executable, tool, other)) == (not replay)

    # Compare contacts to the game's own counters, even with no player event subscribers.
    packets.clear()
    ref = {"Name": player["Name"], "TeamNum": 0}
    bot = {"Name": "PrivateBot", "PrimaryId": "Unknown|0|0", "TeamNum": 1}

    def snapshot(touches, replay=False):
        send(
            "UpdateState",
            {"Game": {"bReplay": replay}, "Players": [dict(player, Touches=touches), dict(bot, Touches=3)]},
        )

    send("RoundStarted")
    snapshot(10)
    send("BallHit", {"Players": [ref], "Ball": {"PreHitSpeed": 30, "PostHitSpeed": 60}})
    send("BallHit", {"Players": [player], "Ball": {"PostHitSpeed": 65}})
    send("BallHit", {"Players": [bot]})
    snapshot(11)
    for i in range(6):
        send(
            "CrossbarHit",
            {
                "BallLastTouch": {"Player": ref},
                "BallSpeed": 83 + i,
                "ImpactForce": 42,
                "BallLocation": {"X": 3, "Y": 4, "Z": 5, "Other": "PrivateLocation"},
            },
        )
    send("GoalScored", {"Scorer": player, "Assister": bot, "GoalSpeed": 91})
    send("GoalReplayStart")
    snapshot(0, True)
    send("BallHit", {"Players": [player]})
    send("GoalReplayEnd")
    snapshot(11)
    snapshot(12)
    send("StatfeedEvent", {"EventName": "Goal", "MainTarget": player})
    send("StatfeedEvent", {"EventName": "Win", "MainTarget": bot})
    send("StatfeedEvent", {"EventName": "private text\nspoof", "MainTarget": bot})
    feed.write_text("\n".join(packets), encoding="utf-8")
    contacts = root / "contacts.jsonl"
    run(*cmd, contacts)
    text = contacts.read_text(encoding="utf-8")
    assert all(s not in text for s in ("Private", "Steam|", "Unknown|", "spoof"))
    header, *rows = map(json.loads, text.splitlines())
    assert rows[2]["players"] == rows[3]["players"] == [rows[12]["scorer"]]
    assert rows[4]["players"] == [rows[12]["assister"]] != rows[2]["players"]
    assert rows[-3]["emitted"] == ["Goal"] and rows[-2]["emitted"] == ["Win"]
    assert rows[6]["emitted"] == ["CrossbarContact", "CrossbarHit"]
    assert all(row["emitted"] == ["CrossbarContact"] for row in rows[7:12])
    assert rows[6]["lastTouch"] == rows[12]["scorer"] and rows[6]["force"] == 42
    assert rows[2]["before"] == 30 and rows[2]["speed"] == 60 and rows[12]["speed"] == 91
    assert "touches" not in rows[14] and rows[17]["touches"] == rows[5]["touches"]
    for i, row in enumerate(rows):
        row["ms"] = i * 10

    def analyze(version, gap):
        contacts.write_text("\n".join(map(json.dumps, [dict(header, version=version), *rows])), encoding="utf-8")
        return run(sys.executable, tool, contacts, "--burst-ms", str(gap), "--timeline")

    report = analyze(2, 10)
    assert "BURST CrossbarHit x6 in 50 ms" in report and "BURST BallHit x2 in 10 ms" in report, report
    assert "P1 | 2 | 2" in report and "P2 | 1 | 0" in report, report
    assert "force=42 X=3 Y=4 Z=5" in report and "before=30 speed=60" in report
    assert "BURST" not in analyze(2, 9)
    for row in rows:
        for field in ("touches", "players", "scorer", "assister", "lastTouch", "player"):
            row.pop(field, None)
    legacy = analyze(1, 10)
    assert "BURST CrossbarHit x6 in 50 ms" in legacy and "players unknown" in legacy
