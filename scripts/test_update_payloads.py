import hashlib
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import update_payloads as catalog


def asset(suffix):
    name = f"ps5-fg-ng-1.0.0{suffix}.elf"
    return {"name": name, "digest": "sha256:" + hashlib.sha256(name.encode()).hexdigest()}


class CatalogTests(unittest.TestCase):
    def setUp(self):
        self.release = {
            "tag_name": "v1.0.0", "published_at": "2026-12-19T19:50:48Z",
            "draft": False, "prerelease": False,
            "assets": [asset("-lsfg4"), asset(""), {"name": "SHA256SUMS.txt"}],
        }
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name) / "payloads.json"
        for mock in (patch.object(catalog, "CATALOG", self.path),
                     patch.object(catalog, "download", self.download)):
            mock.start()
            self.addCleanup(mock.stop)

    def download(self, url):
        if url.endswith("/latest"):
            return json.dumps(self.release).encode()
        return url.split("/")[-1].encode()

    def test_variants_and_unchanged_output(self):
        catalog.main()
        entries = json.loads(self.path.read_text())["payloads"]
        self.assertEqual([e["id"] for e in entries], ["ps5-fg-ng", "ps5-fg-ng-lsfg4"])
        with patch.object(Path, "write_text") as write:
            catalog.main()
            write.assert_not_called()

    def test_partial_release(self):
        self.release["assets"] = [asset("")]
        old = {"id": "ps5-fg-ng-lsfg4", "version": "v0.9"}
        entries = catalog.generate(self.release, [old])["payloads"]
        self.assertEqual(entries[0]["version"], "v1.0.0")
        self.assertEqual(entries[1], old)

    def test_invalid_release_preserves_catalog(self):
        catalog.main()
        before = self.path.read_bytes()
        for change in ({"prerelease": True}, {"draft": True}, {"assets": []},
                       {"assets": [dict(asset(""), digest=None)]},
                       {"assets": [asset(""), dict(asset("-lsfg4"), digest="sha256:" + "0"*64)]}):
            with self.subTest(change=change), patch.dict(self.release, change):
                with self.assertRaises(ValueError):
                    catalog.main()
                self.assertEqual(self.path.read_bytes(), before)
