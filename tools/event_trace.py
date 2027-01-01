"""Inspect an RLOverlay --record-events trace for repeated packets and replay boundaries."""

import argparse
import json
from collections import Counter, deque
from pathlib import Path

ACTIONS = {"GoalScored", "StatfeedEvent", "BallHit", "CrossbarHit", "BoostPickup"}
ONCE = {"MatchStarted", "FirstGoal", "MatchEnded", "MatchResult", "OvertimeStarted"}


class Contacts:
    """Group nearby observations for review without changing event delivery."""

    def __init__(self, gap):
        self.gap = gap
        self.aliases = {}
        self.bursts = Counter()
        self.credits = Counter()
        self.hits = Counter()
        self.touches = {}
        self.group = None

    def alias(self, key):
        return self.aliases.setdefault(key, f"P{len(self.aliases) + 1}")

    def flush(self):
        if self.group and self.count > 1:
            event, players = self.group
            self.bursts[event] += 1
            print(
                f"BURST {event} x{self.count} in {self.last_ms - self.start_ms} ms "
                f"(lines {self.start_line}-{self.last_line}, {', '.join(players) or 'players unknown'})"
            )
        self.group = None

    def observe(self, row, line, replay):
        event, ms = row["event"], row["ms"]
        details = []
        if self.group and ms - self.last_ms > self.gap:
            self.flush()
        if replay or event in (
            "RoundStarted",
            "MatchCreated",
            "MatchDestroyed",
            "GoalScored",
            "GoalReplayStart",
            "GoalReplayEnd",
            "CountdownBegin",
            "MatchEnded",
        ):
            self.flush()
        if replay or event in ("MatchCreated", "MatchDestroyed", "GoalReplayStart", "GoalReplayEnd"):
            self.touches = {}
        if "touches" in row and not replay:
            if not isinstance(row["touches"], dict):
                raise ValueError
            for key, value in row["touches"].items():
                previous = self.touches.get(key)
                if isinstance(previous, int) and isinstance(value, int) and value >= previous:
                    self.credits[self.alias(key)] += value - previous
                    if value > previous:
                        details.append(f"{self.alias(key)} touches +{value - previous}")
            self.touches = row["touches"]
        for role in ("player", "other", "lastTouch", "scorer", "assister"):
            if role in row:
                details.append(f"{role}={self.alias(row[role])}")
        players = tuple(sorted(self.alias(key) for key in row.get("players", [])))
        if players:
            details.append("players=" + ",".join(players))
        for field in ("before", "speed", "force", "X", "Y", "Z"):
            if field in row:
                details.append(f"{field}={row[field]}")
        accepted = event in row["emitted"] or (event == "CrossbarHit" and "CrossbarContact" in row["emitted"])
        if event in ("CrossbarHit", "BallHit") and accepted and not replay:
            if event == "CrossbarHit":
                players = (self.alias(row["lastTouch"]),) if "lastTouch" in row else ()
            else:
                self.hits.update(players)
            group = event, players
            if group != self.group:
                self.flush()
                self.group = group
                self.start_line, self.start_ms, self.count = line, ms, 0
            self.last_line, self.last_ms = line, ms
            self.count += 1
        return " ".join(details)

    def summary(self):
        self.flush()
        if self.bursts:
            print(
                f"Contact bursts (gap <= {self.gap} ms): BallHit={self.bursts['BallHit']}, CrossbarHit={self.bursts['CrossbarHit']}"
            )
        if self.hits or self.credits:
            print("Player | BallHit appearances | observed touch increases")
            for who in self.aliases.values():
                if who in self.hits or who in self.credits:
                    print(f"{who} | {self.hits[who]} | {self.credits.get(who, 'unobserved')}")


def inspect_trace(stream, window, timeline, burst_ms):
    header = json.loads(stream.readline())
    if (
        not isinstance(header, dict)
        or header.get("version") not in (1, 2)
        or header.get("source") not in ("live", "file", "simulation")
    ):
        raise ValueError("Expected an RLOverlay event trace (version 1 or 2)")
    print(f"Source: {header['source']} | comparison window: {window} ms")
    if header["source"] != "live":
        print("Timing reflects playback or simulation, not a live match.")
    if header["version"] == 1:
        print("Version 1: player references, touch counters and unknown award names were not recorded.")
    contacts = Contacts(burst_ms)
    unknown = Counter()
    recent, once, pending = {}, {}, deque()
    inputs, outputs = Counter(), Counter()
    match = score = live_score = None
    replay = flag = False
    reset = replay_clear_seen = False
    last_ms = repeats = reviews = lines = 0
    for line, raw in enumerate(stream, 2):
        try:
            row = json.loads(raw)
            ms, event, emitted = row["ms"], row["event"], row["emitted"]
            if (
                not isinstance(ms, int)
                or ms < last_ms
                or not isinstance(event, str)
                or not isinstance(emitted, list)
                or not all(isinstance(e, str) for e in emitted)
            ):
                raise ValueError
            last_ms = ms
            lines += 1
            guid = row.get("match")
            if (
                reset
                or event in ("Connected", "Disconnected", "ReplayCreated")
                or (guid and match and match != guid and event in ("MatchCreated", "MatchInitialized", "UpdateState"))
            ):
                match = score = live_score = None
                replay = flag = False
                contacts.flush()
                contacts.touches.clear()
                recent.clear()
                once.clear()
                pending.clear()
            reset = event == "MatchDestroyed" and "MatchDestroyed" in emitted
            match = match or guid
            label = row.get("award", event)
            inputs[label] += 1
            outputs.update(emitted)
            if label == "StatAwarded":
                stat = row.get("stat", "unavailable")
                unknown[stat] += 1
                label += f" ({stat})"
            if "GoalReplayStarted" in emitted:
                replay = True
                replay_clear_seen = False
            if any(name in emitted for name in ("GoalReplayEnded", "CountdownStarted", "RoundStarted")):
                replay = flag = False
            changed = False
            if event == "UpdateState":
                current = row.get("replay", flag)
                changed = current != flag or row.get("score", score) != score
                if replay and row.get("replay") is False and (flag or not replay_clear_seen):
                    replay_clear_seen = True
                    print(f"REVIEW line {line} +{ms}ms: replay flag false before GoalReplayEnd")
                    reviews += 1
                flag = current
                score = row.get("score", score)
            state = f"{row['phase']}, score {score['blue']}-{score['orange']}" if score else row["phase"]
            if replay:
                state += ", inside goal replay"
            if flag or row.get("replay"):
                state += ", bReplay"
            extra = contacts.observe(
                row, line, replay or flag or row.get("replay") or row["phase"] in ("ended", "podium", "replay")
            )
            if extra:
                label += " " + extra
            detail = f"line {line} +{ms}ms {label} [{state}] -> {', '.join(emitted) or 'filtered'}"
            if timeline and (event != "UpdateState" or changed or extra or ONCE.intersection(emitted)):
                print(detail)
            if event == "UpdateState" and "score" in row and not (flag or replay):
                if live_score and any(score[team] < live_score[team] for team in ("blue", "orange")):
                    print(f"REVIEW score decreased: {detail}")
                    reviews += 1
                live_score = score
            if replay and event in ACTIONS and emitted:
                print(f"REVIEW emitted during goal replay: {detail}")
                reviews += 1
            for name in ONCE.intersection(emitted):
                if name in once:
                    print(f"REVIEW {name} previously on line {once[name]}: {detail}")
                    reviews += 1
                once[name] = line
            # Compare normalized payloads, never just an award name or a timer.
            while pending and ms - pending[0][0] > window:
                _, old, old_line = pending.popleft()
                if recent.get(old, (None, None))[1] == old_line:
                    del recent[old]
            if event != "UpdateState":
                key = event, row["fingerprint"]
                if key in recent:
                    before, _, previous = recent[key]
                    print(f"REPEAT +{ms - before}ms: {previous}\n{' ' * 8}{detail}")
                    repeats += 1
                recent[key] = ms, line, detail
                pending.append((ms, key, line))
        except (KeyError, TypeError, ValueError) as error:
            raise ValueError(f"Invalid trace row at line {line}") from error
    contacts.summary()
    if unknown:
        print("StatAwarded names:", ", ".join(f"{k}={v}" for k, v in sorted(unknown.items())))
    print(f"{lines} records | {repeats} repeated payloads | {reviews} items to review")
    print("Inputs:", ", ".join(f"{k}={v}" for k, v in sorted(inputs.items())) or "none")
    print("Emitted:", ", ".join(f"{k}={v}" for k, v in sorted(outputs.items())) or "none")
    print("Bursts and repeated payloads can represent separate plays. Emitted counts precede Lua subscriptions.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument(
        "--window-ms",
        type=int,
        default=2000,
        help="Compare identical non-snapshot packets within this interval (default 2000)",
    )
    parser.add_argument(
        "--burst-ms",
        type=int,
        default=100,
        help="Maximum gap between adjacent live contacts in a burst (default 100 ms)",
    )
    parser.add_argument("--timeline", action="store_true", help="Include events, replay flags and score changes")
    args = parser.parse_args()
    if args.window_ms < 0 or args.burst_ms < 0:
        parser.error("--window-ms and --burst-ms must be nonnegative")
    try:
        with args.trace.open(encoding="utf-8") as stream:
            inspect_trace(stream, args.window_ms, args.timeline, args.burst_ms)
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
