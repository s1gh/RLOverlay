"""Fetch the official x86-64 Type 2 runtime, checking its published digest."""

import hashlib
import json
import os
from pathlib import Path
import sys
import time
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen

repo = "AppImage/type2-runtime"
name = "runtime-x86_64"


def fetch(request, timeout):
    for attempt in range(3):
        delay = 2 ** (attempt + 1)
        try:
            with urlopen(request, timeout=timeout) as response:
                return response.read(8 * 1024 * 1024)
        except HTTPError as error:
            error.close()
            headers = error.headers
            limited = error.code == 429 or (
                error.code == 403 and (headers.get("X-RateLimit-Remaining") == "0" or "Retry-After" in headers)
            )
            if attempt == 2 or not (limited or error.code in (500, 502, 503, 504)):
                raise
            if headers.get("Retry-After", "").isdigit():
                delay = max(delay, int(headers["Retry-After"]))
            elif (
                limited
                and headers.get("X-RateLimit-Reset", "").isdigit()
                and headers.get("X-RateLimit-Remaining") == "0"
            ):
                delay = max(delay, int(headers["X-RateLimit-Reset"]) - int(time.time()) + 1)
            elif limited:
                delay = 60 * (attempt + 1)
            if delay > 120:
                raise SystemExit(
                    f"GitHub requested a {delay}s wait. Rerun packaging after the limit resets."
                ) from error
        except (URLError, TimeoutError, ConnectionError):
            if attempt == 2:
                raise
        print(f"Retrying {request.host} in {delay}s", file=sys.stderr)
        time.sleep(delay)


def main(output):
    metadata = Request(f"https://api.github.com/repos/{repo}/releases/tags/continuous")
    if token := os.environ.get("GITHUB_TOKEN"):
        # Never forward this header to a redirect or the public download.
        metadata.add_unredirected_header("Authorization", f"Bearer {token}")
    assets = json.loads(fetch(metadata, 30))["assets"]
    asset = next(item for item in assets if item["name"] == name)
    runtime = fetch(Request(f"https://github.com/{repo}/releases/download/continuous/{name}"), 60)
    digest = "sha256:" + hashlib.sha256(runtime).hexdigest()
    if asset["digest"] != digest or runtime[8:11] != b"AI\x02":
        sys.exit("AppImage runtime integrity check failed")
    print(name, digest)
    Path(output).write_bytes(runtime)


if __name__ == "__main__":
    main(sys.argv[1])
