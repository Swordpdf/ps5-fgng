"""Refresh the catalog from the latest stable FGNG release.

After replacing assets, run Actions > Update Payload Manager catalog > Run workflow
on main. For local verification, run python3 scripts/update_payloads.py.
"""

import hashlib
import json
import re
from pathlib import Path
from urllib.request import urlopen

CATALOG = Path(__file__).resolve().parents[1] / "payloads.json"
REPO = "Swordpdf/ps5-fgng"
VARIANTS = {
    "": ("FGNG", "Frame generation with MOTION and FSR3 for PS5 and PS5 Pro."),
    "-lsfg4": ("FGNG (LSFG 4.0)", "Requires the separate Lossless Scaling pack on the console."),
}


def download(url):
    with urlopen(url, timeout=60) as response:
        return response.read()


def generate(release, previous):
    tag = release["tag_name"]
    if release["draft"] or release["prerelease"] or not re.fullmatch(r"v\d+(?:\.\d+)+", tag):
        raise ValueError(f"Expected a stable release, got {tag}")

    assets = {asset["name"]: asset for asset in release["assets"]}
    old = {entry["id"]: entry for entry in previous}
    entries = []
    updated = False
    for suffix, (name, description) in VARIANTS.items():
        key = "ps5-fg-ng" + suffix
        filename = f"ps5-fg-ng-{tag[1:]}{suffix}.elf"
        if filename not in assets:
            if key in old:
                entries.append(old[key])
            continue

        url = f"https://github.com/{REPO}/releases/download/{tag}/{filename}"
        checksum = hashlib.sha256(download(url)).hexdigest()
        if assets[filename].get("digest") != "sha256:" + checksum:
            raise ValueError(f"Missing or incorrect SHA-256 for {filename}")

        entries.append({
            "id": key,
            "name": name,
            "filename": filename,
            "url": url,
            "version": tag,
            "last_update": release["published_at"][:10],
            "checksum": checksum,
            "description": description,
            "category": "Gaming",
            "author": "Swordpdf",
            "icon_key": "fgng",
        })
        updated = True

    if not updated:
        raise ValueError(f"No matching FGNG payloads for {tag}")
    return {"name": "FGNG", "icons_url": "icons.json", "payloads": entries}


def main():
    release = json.loads(download(f"https://api.github.com/repos/{REPO}/releases/latest"))
    previous = json.loads(CATALOG.read_text())["payloads"] if CATALOG.exists() else []
    output = json.dumps(generate(release, previous), indent=2) + "\n"
    if not CATALOG.exists() or CATALOG.read_text() != output:
        temporary = CATALOG.with_suffix(".json.tmp")
        temporary.write_text(output)
        temporary.replace(CATALOG)


if __name__ == "__main__":
    main()
