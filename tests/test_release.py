import base64
import hashlib
import json
from pathlib import Path
import unittest
from unittest.mock import patch
from urllib.error import HTTPError

from tools import publish_plugins as publisher, registry
from tools.release import plan

SHA = "a" * 40
PUSH = dict(GITHUB_EVENT_NAME="push", GITHUB_REF="refs/heads/main",
            BASE_SHA="b" * 40, GITHUB_SHA=SHA)


class Planning(unittest.TestCase):
    def test_tags_and_manual_build(self):
        core = dict(PUSH, GITHUB_REF="refs/tags/v0.1.19")
        self.assertEqual(plan(core), {"tag": "v0.1.19", "desktop": "true"})
        self.assertEqual(plan(dict(core, GITHUB_EVENT_NAME="release")), {})
        self.assertEqual(plan(dict(core, GITHUB_EVENT_NAME="workflow_dispatch")),
                         {"desktop": "true"})
        tag = "plugin-ball-speed-v1.2.3"
        self.assertEqual(plan(dict(PUSH, GITHUB_REF="refs/tags/" + tag)),
                         {"plugins": "ball-speed", "publish": "ball-speed", "tag": tag})
        for bad in ("v1", "plugin-bad.path-v1.0.0", "v01.2.3"):
            with self.assertRaises(SystemExit):
                plan(dict(PUSH, GITHUB_REF="refs/tags/" + bad))

    def test_mixed_changes(self):
        for event in ("push", "pull_request"):
            env = dict(PUSH, GITHUB_EVENT_NAME=event)
            self.assertEqual(plan(env, lambda *_: ["src/main.cpp", "registry/plugins.json"]), {})
            paths = ["server/Hub.cs", "src/main.cpp", "plugins/bingo/main.lua",
                     "plugins/shots/style.qss", "plugins/bingo/plugin.json"]
            self.assertEqual(plan(env, lambda *_: paths),
                             {"plugins": "bingo shots", "server": "true"})

    def test_initial_coverage_and_permissions(self):
        initial = json.loads(Path("registry/initial.json").read_bytes())
        existing = registry.verify(registry.CATALOG.read_bytes())["plugins"]
        registered = {p["id"] for p in existing if p["repository"] == registry.OFFICIAL}
        bundled = {p.parent.name for p in Path("plugins").glob("*/plugin.json")}
        self.assertTrue(bundled <= registered | initial.keys())
        for plugin in initial.keys() - registered:
            manifest = json.loads(Path("plugins", plugin, "plugin.json").read_bytes())
            self.assertEqual(initial[plugin], manifest["version"])
        diff = lambda *_: ["registry/initial.json"]
        if not registered.intersection(initial):
            self.assertEqual(set(plan(PUSH, diff)["publish"].split()), set(initial))
        self.assertNotIn("publish", plan(dict(PUSH, GITHUB_EVENT_NAME="pull_request"), diff))
        self.assertNotIn("publish", plan(dict(PUSH, BASE_SHA="0" * 40), diff))


class Registration(unittest.TestCase):
    def setUp(self):
        self.entry = dict(id="shots", version="1.0.0", api=1, repository=registry.OFFICIAL,
                          sha256="a" * 64, minCore="0.1.18")
        self.data = json.dumps(self.entry).encode()
        self.tag = "plugin-shots-v1.0.0"
        self.release = dict(tag_name=self.tag, draft=False, prerelease=True, assets=[
            dict(name="shots.rlplugin", digest="sha256:" + self.entry["sha256"]),
            dict(name="entry.json", digest="sha256:" + hashlib.sha256(self.data).hexdigest())])
        self.batch = [(self.data, self.tag, self.release)]

    def snapshot(self, *entries):
        data = json.dumps(dict(schema=1, plugins=entries)).encode()
        return dict(sha=hashlib.sha256(data).hexdigest(), content=base64.b64encode(data))

    @patch.object(publisher.time, "sleep")
    @patch.object(publisher, "api")
    def test_parallel_registration(self, api, sleep):
        other = dict(self.entry, id="session")
        current = self.snapshot(other)
        api.side_effect = [self.snapshot(), HTTPError("", 409, "conflict", {}, None), current, {}]
        publisher.register(self.batch)
        payload = api.call_args.args[1]
        self.assertEqual(payload["sha"], current["sha"])
        self.assertEqual(registry.verify(base64.b64decode(payload["content"]))["plugins"],
                         [other, self.entry])

    @patch.object(publisher, "api")
    def test_no_write_on_rerun_or_missing_assets(self, api):
        api.return_value = self.snapshot(self.entry)
        publisher.register(self.batch)
        self.assertEqual(api.call_count, 1)
        self.release["assets"].pop()
        with self.assertRaises(ValueError):
            publisher.register(self.batch)
        self.assertEqual(api.call_count, 2)
