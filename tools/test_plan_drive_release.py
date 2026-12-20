"""Local rotation checks with synthetic files and metadata."""
import tempfile
import unittest
from pathlib import Path
from zipfile import ZipFile

from plan_drive_release import plan


def name(n):
    return f"GHOVLZ-0.{n}-Windows-x64.zip"


def build(n):
    return dict(id=f"slot{n}", title=name(n), parent_ids=["home"], shared=False,
                mime_type="application/zip", sha256_checksum=f"{n:064x}",
                modified_time=f"2026-01-{n:02d}T12:34:56.789Z")


class Rotation(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.archive = self.folder / name(6)
        with ZipFile(self.archive, "w") as z:
            z.writestr("GHOVLZ DAW.exe", "demo")
            z.writestr("GhovlzPluginScan.exe", "scanner")
        self.inventory = {"root_id": "home", "files": [build(i) for i in range(5, 0, -1)]}

    def test_rotation_and_retry(self):
        files = self.inventory["files"]
        sixth = plan(self.archive, self.inventory)
        self.assertEqual(sixth["action"], "update_file")
        self.assertEqual(sixth["args"]["fileId"], "slot1")
        self.assertEqual(sixth["args"]["name"], name(6))
        files[-1] = dict(build(6), id="slot1", sha256_checksum=sixth["sha256"])
        self.assertEqual(plan(self.archive, self.inventory)["action"], "skip")
        seventh = self.folder / name(7)
        with ZipFile(seventh, "w") as z:
            z.writestr("GHOVLZ DAW.exe", "next")
            z.writestr("GhovlzPluginScan.exe", "scanner")
        self.assertEqual(plan(seventh, self.inventory)["args"]["fileId"], "slot2")

    def test_only_private_root_zips_count(self):
        files = self.inventory["files"]
        files.pop()
        files.extend([{"title": "GHOVLZ-Desk-0.1.14-debug.apk"},
                      dict(build(1), mime_type="application/vnd.google-apps.folder"),
                      dict(build(1), shared=True), dict(build(1), parent_ids=["nested"]),
                      dict(build(1), trashed=True), dict(build(1), drive_id="other")])
        action = plan(self.archive, self.inventory)
        self.assertEqual(action["action"], "upload_file")
        self.assertEqual(action["args"]["file_name"], name(6))
        self.assertNotIn("fileId", action["args"])

    def test_collision_or_unverified_input_stops_rotation(self):
        for row in [build(6), build(7), build(1), dict(build(7), shared=None),
                    dict(build(7), sha256_checksum=None), dict(build(7), parent_ids=[])]:
            with self.subTest(row=row), self.assertRaises(ValueError):
                plan(self.archive, dict(self.inventory, files=self.inventory["files"] + [row]))

    def test_invalid_archive(self):
        with ZipFile(self.archive, "w") as z:
            z.writestr("notes.txt", "wrong file")
        with self.assertRaises(ValueError):
            plan(self.archive, self.inventory)


if __name__ == "__main__":
    unittest.main()
