"""Offline checks for the official plugin release and review workflow."""
import hashlib
import json
import unittest

from tools import registry


class RegistryTests(unittest.TestCase):
    def setUp(self):
        self.tag = "plugin-velocity-v1.10.0"
        self.entry = dict(id="velocity", version="1.10.0", api=1,
                          repository=registry.OFFICIAL, sha256="a" * 64)
        self.catalog = b'{"schema":1,"plugins":[]}'
        self.release = dict(tag_name=self.tag, draft=False, prerelease=True)

    def propose(self, **changes):
        data = json.dumps(self.entry).encode()
        assets = [
            dict(name="velocity.rlplugin", digest="sha256:" + self.entry["sha256"]),
            dict(name="entry.json", digest="sha256:" + hashlib.sha256(data).hexdigest()),
        ]
        release = dict(self.release, assets=assets)
        release.update(changes)
        return registry.propose(self.catalog, data, self.tag, release)

    def test_first_release_and_rerun(self):
        self.catalog = self.propose()
        self.assertEqual(json.loads(self.catalog)["plugins"], [self.entry])
        self.assertEqual(self.propose(), self.catalog)

    def test_upgrade_preserves_other_plugins(self):
        other = dict(self.entry, id="shots")
        older = dict(self.entry, version="1.9.0")
        self.catalog = json.dumps(dict(schema=1, plugins=[older, other])).encode()
        self.assertEqual(json.loads(self.propose())["plugins"], [self.entry, other])

    def test_reject_replacement_and_downgrade(self):
        for version in ("1.10.0", "2.0.0"):
            previous = dict(self.entry, version=version, sha256="b" * 64)
            self.catalog = json.dumps(dict(schema=1, plugins=[previous])).encode()
            with self.assertRaises(ValueError):
                self.propose()

    def test_require_published_official_prerelease(self):
        for change in (dict(draft=True), dict(prerelease=False), dict(tag_name="v1.10.0")):
            with self.assertRaises(ValueError):
                self.propose(**change)
        self.entry["repository"] = "other/repo"
        with self.assertRaises(ValueError):
            self.propose()

    def test_tag_must_identify_the_packaged_version(self):
        for tag in ("plugin-shots-v1.10.0", "plugin-velocity-v1.9.0"):
            self.tag = tag
            with self.assertRaises(ValueError):
                self.propose(tag_name=tag)

    def test_require_both_asset_digests(self):
        entry_digest = hashlib.sha256(json.dumps(self.entry).encode()).hexdigest()
        metadata = dict(name="entry.json", digest="sha256:" + entry_digest)
        package = dict(name="velocity.rlplugin", digest="sha256:" + self.entry["sha256"])
        for assets in ([package], [metadata], [metadata, dict(package, digest="sha256:" + "b" * 64)],
                       [package, dict(metadata, digest=None)]):
            with self.assertRaises(ValueError):
                self.propose(assets=assets)
