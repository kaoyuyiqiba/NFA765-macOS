#!/usr/bin/env python3
"""Fetch pinned OpenBSD files, verifying mirror bytes against GitHub Git blob IDs."""
import base64
import concurrent.futures
import hashlib
import json
import pathlib
import shutil
import subprocess
import urllib.request
import urllib.error

ROOT = pathlib.Path(__file__).resolve().parent.parent
REV = "9d744686b24f92bf6b45ab8178191c31ccb26da5"


def main():
    tree = json.loads((ROOT / "config/openbsd-sys-tree.json").read_text())
    index = {"sys/" + entry["path"]: entry for entry in tree["tree"]}
    paths = (ROOT / "config/openbsd-files.txt").read_text().splitlines()
    records = []

    def fetch(path):
        entry = index[path]
        assert entry["type"] == "blob" and entry["mode"] == "100644"
        output = ROOT / "upstream/openbsd" / path
        data = output.read_bytes() if output.exists() else None
        def blob(data):
            return hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()
        if data is None or blob(data) != entry["sha"]:
            errors = []
            for host in ("gcore.jsdelivr.net", "testingcf.jsdelivr.net", "fastly.jsdelivr.net"):
                url = f"https://{host}/gh/openbsd/src@{REV}/{path}"
                try:
                    with urllib.request.urlopen(url, timeout=30) as response:
                        data = response.read()
                    if blob(data) != entry["sha"]:
                        raise RuntimeError(f"Source blob mismatch: {path}")
                    break
                except (OSError, RuntimeError) as error:
                    errors.append(str(error))
            else:
                url = f"https://api.github.com/repos/openbsd/src/git/blobs/{entry['sha']}"
                req = urllib.request.Request(url, headers={"User-Agent": "Nfa765-source-importer"})
                with urllib.request.urlopen(req, timeout=30) as response:
                    data = base64.b64decode(json.load(response)["content"])
                if blob(data) != entry["sha"]:
                    raise RuntimeError(f"Source blob mismatch: {path}")
            output.parent.mkdir(parents=True, exist_ok=True)
            output.write_bytes(data)
        return {"path": path, "git_blob_sha1": entry["sha"],
                "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data)}

    with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
        for record in pool.map(fetch, paths):
            records.append(record)
            print("verified", record["path"], flush=True)
    (ROOT / "config/openbsd-lock.json").write_text(json.dumps(
        {"repo": "openbsd/src", "revision": REV, "files": records}, indent=2) + "\n")
    work = ROOT / "openbsd"
    if work.exists():
        print("Working copy exists; pristine cache verified, no edits overwritten.")
        return
    shutil.copytree(ROOT / "upstream/openbsd", work)
    for patch in sorted((ROOT / "patches/net80211").glob("*.patch")):
        subprocess.run(["patch", "-p1", "--forward", "-i", str(patch)], cwd=work, check=True)
    print("OpenBSD qwx + net80211 imported; no driver installed or loaded.")


if __name__ == "__main__":
    main()
