#!/usr/bin/env python3
"""Prepare a private loader SDK with firmware 14.40 support. See docs/TOOLCHAIN.md."""
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile
import urllib.request


SDK = "https://github.com/ps5-payload-dev/sdk"
SDK_SHA256 = "2993a69e52fea04a32bf1753318fc60b3f918ab635bdf946870e7d1849557bb2"
CRT_REV = "dfcd88c5b30c6afd60a8ee771e46fef23e6a6aa0"
CRT_SHA256 = "f7c0c8f221c4634355576b4e12d83bda072df0f0614e77147828bc43c6cb1955"


def fetch(url, dest, expected):
    print(f"Fetching {url}", flush=True)
    with urllib.request.urlopen(url, timeout=60) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != expected:
        raise SystemExit(f"SHA-256 mismatch for {url}")
    dest.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, nargs="?", default=Path("build/ps5-payload-sdk"))
    dest = parser.parse_args().destination.absolute()
    if dest.exists() or dest.is_symlink():
        raise SystemExit(f"{dest} already exists. Choose a new destination.")
    dest.parent.mkdir(parents=True, exist_ok=True)

    # Stage the SDK beside the destination. Only publish it after the CRT build succeeds.
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        work = Path(tmp)
        fetch(f"{SDK}/releases/download/v0.50/ps5-payload-sdk.zip", work / "sdk.zip", SDK_SHA256)
        fetch(f"{SDK}/archive/{CRT_REV}.tar.gz", work / "crt.tar.gz", CRT_SHA256)
        # The SDK's compiler wrappers need the Unix permissions and links in the zip.
        subprocess.run(["unzip", "-q", "sdk.zip"], cwd=work, check=True)
        tree = f"sdk-{CRT_REV}"
        subprocess.run(["tar", "-xzf", "crt.tar.gz", f"{tree}/Makefile.inc", f"{tree}/crt"],
                       cwd=work, check=True)
        subprocess.run(["make", "-C", f"{tree}/crt", "crt1.o"], cwd=work, check=True)
        sdk = work / "ps5-payload-sdk"
        (work / tree / "crt/crt1.o").replace(sdk / "target/lib/crt1.o")
        sdk.rename(dest)
    print(f"Loader SDK ready at {dest}")


if __name__ == "__main__":
    main()
