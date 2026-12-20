#!/usr/bin/env python3
"""Print one Google Drive connector action for a portable. Never writes to Drive."""
from __future__ import annotations

import argparse
import hashlib
import json
import re
from datetime import datetime
from pathlib import Path
from zipfile import BadZipFile, ZipFile

BUILD = re.compile(r"GHOVLZ-[0-9]+\.[0-9]+(?:\.[0-9]+)?-Windows-x64\.zip")
LIMIT = 5
ZIP = "application/zip"


def plan(archive: Path, inventory: dict) -> dict:
    path = archive.resolve(strict=True)
    if not BUILD.fullmatch(path.name):
        raise ValueError("Expected GHOVLZ-<version>-Windows-x64.zip")
    with ZipFile(path) as package:
        required = {"GHOVLZ DAW.exe", "GhovlzPluginScan.exe"}
        if not required.issubset(package.namelist()) or package.testzip():
            raise ValueError("Incomplete or corrupt portable")
    sha = hashlib.sha256(path.read_bytes()).hexdigest()
    result = {"sha256": sha, "size": path.stat().st_size}
    root, files = inventory["root_id"], inventory["files"]
    if not isinstance(root, str) or not root.strip() or not isinstance(files, list):
        raise ValueError("Expected a verified My Drive root ID and file list")

    builds = {}
    seen = set()
    for f in files:
        title = f["title"]
        if not BUILD.fullmatch(title) or f.get("trashed"):
            continue
        if not f.get("parent_ids"):
            raise ValueError(f"Missing parents for {title}")
        if f["parent_ids"] != [root]:
            continue
        if (f.get("drive_id") or f.get("shared") is True or f.get("shortcut_target_id")
                or f["mime_type"] != ZIP or f.get("file_or_folder") == "folder"):
            if title == path.name:
                raise ValueError(f"Name in use by another item: {title}")
            continue
        digest = f.get("sha256_checksum") or ""
        if (f.get("shared") is not False or not f.get("id")
                or not re.fullmatch("[0-9a-fA-F]{64}", digest)):
            raise ValueError(f"Unverified Drive metadata for {title}")
        when = datetime.fromisoformat(f["modified_time"].replace("Z", "+00:00"))
        if when.tzinfo is None or title in builds or f["id"] in seen:
            raise ValueError(f"Ambiguous Drive metadata for {title}")
        seen.add(f["id"])
        builds[title] = (when, f["id"], digest.lower())

    if path.name in builds and builds[path.name][2] != sha:
        raise ValueError("Different bytes already use this build name. Increment the version.")
    for title, (_, file_id, digest) in builds.items():
        if digest == sha:
            return dict(result, action="skip", args={}, existing_id=file_id, existing_title=title)
    if len(builds) > LIMIT:
        raise ValueError("More than five matching builds. Check the inventory before rotating.")
    args = {"file_uri": str(path), "mime_type": ZIP}
    if len(builds) < LIMIT:
        return dict(result, action="upload_file", args=dict(args, file_name=path.name))
    # A replaced slot keeps its creation timestamp. Rotate by its most recent write.
    oldest = min(builds, key=builds.get)
    when, file_id, digest = builds[oldest]
    return dict(result, action="update_file", args=dict(args, fileId=file_id, name=path.name),
                previous={"title": oldest, "sha256": digest, "modified_time": when.isoformat()})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("inventory", type=Path)
    options = parser.parse_args()
    try:
        data = json.loads(options.inventory.read_text(encoding="utf-8-sig"))
        print(json.dumps(plan(options.archive, data), indent=2))
    except (OSError, BadZipFile, KeyError, AttributeError, TypeError, ValueError) as error:
        parser.error(str(error))
