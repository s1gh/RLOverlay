import unittest

from tools.release import CHECKS, PACKAGES, plan, source_run


SHA = "a" * 40
PUSH = {"GITHUB_EVENT_NAME": "push", "GITHUB_REF": "refs/heads/main"}
TAG = dict(PUSH, GITHUB_REF="refs/tags/v0.1.0", GITHUB_REF_NAME="v0.1.0", GITHUB_SHA=SHA)


class Promotion(unittest.TestCase):
    def setUp(self):
        self.run_data = dict(id=42, path=".github/workflows/release.yml", event="push",
                             head_branch="main", head_sha=SHA, status="completed", conclusion="success")
        self.jobs = [dict(name=name, conclusion="success") for name in CHECKS]
        self.artifacts = [dict(name=name, expired=False) for name in PACKAGES]

    def fetch(self, path):
        if path.startswith("workflows/"):
            self.assertIn("head_sha=" + SHA, path)
            return {"workflow_runs": [self.run_data]}
        return {
            "runs/42": dict(self.run_data, status="completed"),
            "runs/42/jobs?per_page=100": {"jobs": self.jobs},
            "runs/42/artifacts": {"artifacts": self.artifacts},
        }[path]

    def test_wait_for_exact_build(self):
        self.run_data["status"] = "in_progress"
        waits = []
        self.assertEqual(source_run(SHA, self.fetch, waits.append), 42)
        self.assertEqual(waits, [20])

    def test_reject_other_sources(self):
        for change in (dict(head_branch="feature"), dict(head_sha="b" * 40),
                       dict(event="pull_request"), dict(path="other.yml")):
            with self.subTest(change=change):
                self.assertIsNone(source_run(SHA, lambda _: {"workflow_runs": [self.run_data | change]}))

    def test_failed_build_or_missing_checks(self):
        self.run_data["conclusion"] = "failure"
        with self.assertRaises(SystemExit):
            source_run(SHA, self.fetch)
        self.run_data["conclusion"] = "success"
        self.jobs[0]["conclusion"] = "skipped"
        with self.assertRaises(SystemExit):
            source_run(SHA, self.fetch)

    def test_expired_build(self):
        self.artifacts[0]["expired"] = True
        self.assertIsNone(source_run(SHA, self.fetch))
        self.assertEqual(plan(TAG, lambda _: None), {"tag": "v0.1.0"})

    def test_only_tag_events_promote_packages(self):
        for event in (TAG, dict(TAG, GITHUB_EVENT_NAME="release")):
            self.assertEqual(plan(event, lambda sha: 42 if sha == SHA else None),
                             {"tag": "v0.1.0", "run_id": 42})

    def test_branches_and_manual_runs_never_publish(self):
        for event in (PUSH, dict(PUSH, GITHUB_REF="refs/heads/v0.1.0"),
                      dict(TAG, GITHUB_EVENT_NAME="workflow_dispatch"),
                      dict(PUSH, GITHUB_EVENT_NAME="pull_request")):
            with self.subTest(event=event):
                self.assertEqual(plan(event, lambda _: self.fail("unexpected artifact lookup")), {})

    def test_invalid_version(self):
        with self.assertRaises(SystemExit):
            plan(dict(TAG, GITHUB_REF="refs/tags/v1", GITHUB_REF_NAME="v1"))

    def test_plugin_tag_builds_separately(self):
        plugin = "plugin-shots-v1.0.1"
        self.assertEqual(plan(dict(TAG, GITHUB_REF="refs/tags/" + plugin, GITHUB_REF_NAME=plugin)),
                         {"tag": plugin})
