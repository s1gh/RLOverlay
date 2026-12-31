import unittest

from tools.release import CHECKS, PACKAGES, plan, source_run


SHA = "a" * 40
REQUEST = {"tag": "v0.1.0", "commit": SHA}
PUSH = {"GITHUB_EVENT_NAME": "push", "GITHUB_REF": "refs/heads/main", "BEFORE": SHA}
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
        self.assertEqual(plan(TAG, REQUEST, lambda _: None), {"tag": "v0.1.0"})
        with self.assertRaises(SystemExit):
            plan(PUSH, REQUEST, lambda _: None)

    def test_tag_and_explicit_promotion(self):
        for event in (TAG, PUSH, dict(TAG, GITHUB_EVENT_NAME="release")):
            self.assertEqual(plan(event, REQUEST, lambda sha: 42 if sha == SHA else None),
                             {"tag": "v0.1.0", "target": SHA, "run_id": 42})
        self.assertEqual(plan(dict(PUSH, BEFORE="b" * 40), REQUEST), {})
        self.assertEqual(plan(dict(TAG, GITHUB_EVENT_NAME="workflow_dispatch"), REQUEST), {})
        self.assertEqual(plan(dict(PUSH, GITHUB_EVENT_NAME="pull_request"), REQUEST), {})
        plugin = "plugin-shots-v1.0.1"
        self.assertEqual(plan(dict(TAG, GITHUB_REF="refs/tags/" + plugin, GITHUB_REF_NAME=plugin), REQUEST),
                         {"tag": plugin})
