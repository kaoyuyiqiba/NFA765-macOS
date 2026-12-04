#!/usr/bin/env python3
"""Fetch pinned upstream blobs and verify the firmware shipped in every build."""
import concurrent.futures
import base64
import hashlib
import json
import pathlib
import posixpath
import sys
import urllib.error
import urllib.request
import urllib.parse

ROOT = pathlib.Path(__file__).resolve().parent.parent
REVISION = "c822cbbb14ce5b8ee1f27346220640ac350bbf34"
ORIGIN = "https://gitlab.com/kernel-firmware/linux-firmware"
FW = ROOT / "firmware"


def git_blob(data):
    return hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()


def fetch():
    tree = json.loads((ROOT / "config/firmware-tree.json").read_text())
    entries = [entry for entry in tree if entry["type"] == "blob"]
    if any(entry["mode"] != "100644" for entry in entries):
        raise RuntimeError("Upstream symlinks need explicit resolution")

    def download(entry):
        path = entry["path"]
        url = f"{ORIGIN}/-/raw/{REVISION}/{path}"
        dest = FW / path
        if dest.exists() and git_blob(dest.read_bytes()) == entry["id"]:
            data = dest.read_bytes()
        else:
            try:
                with urllib.request.urlopen(url, timeout=30) as response:
                    data = response.read()
            except (urllib.error.URLError, TimeoutError):
                api = ("https://gitlab.com/api/v4/projects/"
                       "kernel-firmware%2Flinux-firmware/repository/blobs/" + entry["id"])
                with urllib.request.urlopen(api, timeout=60) as response:
                    blob = json.load(response)
                data = base64.b64decode(blob["content"])
            if git_blob(data) != entry["id"]:
                raise RuntimeError(f"Upstream blob mismatch: {path}")
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
        print(f"Verified {path}: {len(data)} bytes", flush=True)
        return {"path": path, "bytes": len(data), "git_blob_sha1": entry["id"],
                "sha256": hashlib.sha256(data).hexdigest(), "url": url}

    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        files = list(pool.map(download, entries))
    for name in ("WHENCE", "LICENSE.QualcommAtheros_ath10k"):
        url = ("https://gitlab.com/api/v4/projects/kernel-firmware%2Flinux-firmware/"
               "repository/files/" + urllib.parse.quote(name, safe="") + "?ref=" + REVISION)
        with urllib.request.urlopen(url, timeout=30) as response:
            record = json.load(response)
        data = base64.b64decode(record["content"])
        if git_blob(data) != record["blob_id"]:
            raise RuntimeError(f"Metadata blob mismatch: {name}")
        (FW / name).write_bytes(data)
        files.append({"path": name, "bytes": len(data), "git_blob_sha1": git_blob(data),
                      "sha256": hashlib.sha256(data).hexdigest(), "url": url})
    # linux-firmware creates these links at install time from WHENCE. Materialize
    # them as files so a ZIP or FAT filesystem does not lose the firmware aliases.
    by_path = {entry["path"]: entry for entry in files}
    for line in (FW / "WHENCE").read_text().splitlines():
        if not line.startswith("Link: ath11k/WCN6855/hw2.1/"):
            continue
        alias, target = line[len("Link: "):].split(" -> ")
        source = posixpath.normpath(posixpath.join(posixpath.dirname(alias), target))
        if source not in by_path or not alias.startswith("ath11k/WCN6855/hw2.1/"):
            raise RuntimeError("Unexpected upstream firmware alias")
        data = (FW / source).read_bytes()
        destination = FW / alias
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
        files.append({**by_path[source], "path": alias, "alias_of": source,
                      "upstream_link_target": target})
    manifest = {"origin": ORIGIN, "revision": REVISION, "upstream_tag": "20260309",
                "files": sorted(files, key=lambda entry: entry["path"])}
    (FW / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")


def verify():
    manifest = json.loads((FW / "manifest.json").read_text())
    if manifest["revision"] != REVISION or manifest["origin"] != ORIGIN:
        raise RuntimeError("Firmware source pin mismatch")
    required = {f"ath11k/WCN6855/hw2.0/{name}" for name in
                ("amss.bin", "m3.bin", "board-2.bin", "regdb.bin", "Notice.txt")}
    required |= {f"ath11k/WCN6855/hw2.0/nfa765/{name}" for name in
                 ("amss.bin", "m3.bin", "Notice.txt")}
    required |= {"ath11k/WCN6855/hw2.1/" + name for name in
                 ("amss.bin", "m3.bin", "board-2.bin", "regdb.bin",
                  "nfa765/amss.bin", "nfa765/m3.bin")}
    seen = set()
    for entry in manifest["files"]:
        path = pathlib.PurePosixPath(entry["path"])
        if path.is_absolute() or ".." in path.parts or entry["path"] in seen:
            raise RuntimeError("Invalid firmware manifest path")
        seen.add(entry["path"])
        data = (FW / path).read_bytes()
        if (len(data) != entry["bytes"] or
                hashlib.sha256(data).hexdigest() != entry["sha256"] or
                git_blob(data) != entry["git_blob_sha1"]):
            raise RuntimeError(f"Firmware checksum mismatch: {path}")
        if "alias_of" in entry and data != (FW / entry["alias_of"]).read_bytes():
            raise RuntimeError(f"Firmware alias mismatch: {path}")
    if not required <= seen:
        raise RuntimeError(f"Required firmware absent: {required - seen}")
    if not (FW / "LICENSE.QualcommAtheros_ath10k").is_file():
        raise RuntimeError("Upstream firmware redistribution licence missing")
    print(f"Firmware verified: {len(seen)} files at {REVISION}")


if __name__ == "__main__":
    if sys.argv[1:] == ["fetch"]:
        fetch()
    elif sys.argv[1:] == ["verify"]:
        verify()
    else:
        sys.exit("Usage: firmware.py fetch|verify")
