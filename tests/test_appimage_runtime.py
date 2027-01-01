import hashlib
import io
import json
import os
from pathlib import Path
import runpy
import tempfile
import unittest
from unittest.mock import patch
from urllib.error import HTTPError
from urllib.request import HTTPRedirectHandler

SCRIPT = Path(__file__).resolve().parents[1] / "packaging/appimage-runtime.py"
RUNTIME = bytes(8) + b"AI\x02"


def metadata(runtime=RUNTIME):
    digest = "sha256:" + hashlib.sha256(runtime).hexdigest()
    return io.BytesIO(json.dumps({"assets": [{"name": "runtime-x86_64", "digest": digest}]}).encode())


class AppImageRuntime(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.output = Path(directory.name) / "runtime"
        self.enterContext(patch.dict(os.environ, {"GITHUB_TOKEN": "test-token"}))
        self.open = self.enterContext(patch("urllib.request.urlopen"))
        self.sleep = self.enterContext(patch("time.sleep"))
        self.download = runpy.run_path(str(SCRIPT))["main"]

    def test_token_only_on_metadata(self):
        self.open.side_effect = [metadata(), io.BytesIO(RUNTIME)]
        self.download(self.output)
        self.assertEqual(self.output.read_bytes(), RUNTIME)
        api, asset = [call.args[0] for call in self.open.call_args_list]
        self.assertEqual(api.host, "api.github.com")
        self.assertEqual(api.get_header("Authorization"), "Bearer test-token")
        redirect = HTTPRedirectHandler().redirect_request(api, None, 302, "", {}, "https://example.org/")
        self.assertFalse(redirect.has_header("Authorization"))
        self.assertFalse(asset.has_header("Authorization"))

    def test_local_download_and_retries(self):
        del os.environ["GITHUB_TOKEN"]
        self.open.side_effect = [
            HTTPError("", 403, "rate limit exceeded", {"Retry-After": "7"}, None),
            metadata(),
            TimeoutError(),
            io.BytesIO(RUNTIME),
        ]
        self.download(self.output)
        self.assertEqual([c.args[0] for c in self.sleep.call_args_list], [7, 2])
        self.assertTrue(all(not c.args[0].has_header("Authorization") for c in self.open.call_args_list))

    @patch("time.time", return_value=1000)
    def test_primary_rate_limit_waits_for_reset(self, _clock):
        headers = {"X-RateLimit-Remaining": "0", "X-RateLimit-Reset": "1010"}
        self.open.side_effect = [
            HTTPError("", 403, "rate limit exceeded", headers, None),
            metadata(),
            io.BytesIO(RUNTIME),
        ]
        self.download(self.output)
        self.sleep.assert_called_once_with(11)

    def test_permanent_denial_and_long_rate_limit(self):
        self.open.side_effect = HTTPError("", 403, "Forbidden", {}, None)
        with self.assertRaises(HTTPError):
            self.download(self.output)
        self.open.side_effect = HTTPError("", 429, "Rate limited", {"Retry-After": "300"}, None)
        with self.assertRaisesRegex(SystemExit, "300s"):
            self.download(self.output)
        self.sleep.assert_not_called()

    def test_bounded_attempts(self):
        self.open.side_effect = HTTPError("", 503, "Unavailable", {}, None)
        with self.assertRaises(HTTPError):
            self.download(self.output)
        self.assertEqual(self.open.call_count, 3)
        self.assertFalse(self.output.exists())

    def test_reject_corrupt_or_wrong_type(self):
        for advertised in (RUNTIME, b"invalid"):
            self.open.side_effect = [metadata(advertised), io.BytesIO(b"invalid")]
            with self.assertRaisesRegex(SystemExit, "integrity"):
                self.download(self.output)
            self.assertFalse(self.output.exists())
