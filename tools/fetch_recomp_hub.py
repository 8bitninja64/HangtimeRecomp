#!/usr/bin/env python3
"""Fetches the pinned Recomp Hub release (github.com/8bitninja64/recomp-hub, GPL-3.0-or-later) that the
release packages ship as the game's launcher (launcher[.exe]; FULL_GAME.md "Recomp Hub"), checks its
SHA-256 and unpacks it.

    python tools/fetch_recomp_hub.py windows|linux [out folder]

Prints the folder holding recomp-hub(.exe), LICENSE and THIRD_PARTY_NOTICES.txt (default
build/recomp-hub/<version>-<platform>, reused while its stamp matches). package_release.py calls
fetch(). To move to a newer Recomp Hub, change VERSION and the two SHA-256 values (the release's
SHA256SUMS), then run verify_recomp_hub.py and try the package in the Hub's window."""
import hashlib
import io
import os
import shutil
import sys
import tarfile
import urllib.request
import zipfile
from pathlib import Path

VERSION = "0.3.0"
BASE = f"https://github.com/8bitninja64/recomp-hub/releases/download/v{VERSION}/"
ASSETS = {
    "windows": (f"recomp-hub-{VERSION}-windows-x64.zip",
                "be91b17fbde0f70ddf50256dcdb8ae13d34192996d311e30797884f90ea59e96", "recomp-hub.exe"),
    "linux": (f"recomp-hub-{VERSION}-linux-x64.tar.gz",
              "c445ccc9246e755b03dc754a68f2771ea668ee2714ccbf58ffbe173ac372c1ca", "recomp-hub"),
}
WANTED = ("LICENSE", "THIRD_PARTY_NOTICES.txt")
DEFAULT_ROOT = Path(__file__).resolve().parent.parent / "build" / "recomp-hub"


def default_dir(platform):
    return DEFAULT_ROOT / f"{VERSION}-{platform}"


def fetch(platform, out=None):
    """The unpacked folder for `platform` (downloaded and checked once)."""
    name, digest, program = ASSETS[platform]
    out = Path(out) if out else default_dir(platform)
    stamp = out / ".source"
    if stamp.is_file() and stamp.read_text().strip() == digest and (out / program).is_file():
        return out
    with urllib.request.urlopen(BASE + name, timeout=120) as response:
        data = response.read()
    got = hashlib.sha256(data).hexdigest()
    if got != digest:
        sys.exit(f"{name}: SHA-256 {got}, expected {digest}")
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    wanted = (program,) + WANTED
    found = set()
    # Only these files are taken, by their base names, so no path inside the archive is ever used.
    if name.endswith(".zip"):
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            for info in archive.infolist():
                base = info.filename.rstrip("/").split("/")[-1]
                if base in wanted and not info.is_dir():
                    (out / base).write_bytes(archive.read(info))
                    found.add(base)
    else:
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
            for member in archive.getmembers():
                base = member.name.rstrip("/").split("/")[-1]
                if base in wanted and member.isfile():
                    (out / base).write_bytes(archive.extractfile(member).read())
                    found.add(base)
    missing = set(wanted) - found
    if missing:
        sys.exit(f"{name}: missing {', '.join(sorted(missing))}")
    os.chmod(out / program, 0o755)
    stamp.write_text(digest + "\n", newline="\n")
    return out


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ASSETS:
        sys.exit(__doc__)
    print(fetch(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None))


if __name__ == "__main__":
    main()
