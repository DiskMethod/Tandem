"""File changes and protocol ID changes are separate catalog diagnostics."""

import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest


PROJECT = Path(__file__).resolve().parents[2]


class CatalogChanges(unittest.TestCase):
    def setUp(self) -> None:
        temp = TemporaryDirectory(prefix="Tandem catalog ")
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.tool = root / "tools" / "catalog.py"
        self.tool.parent.mkdir()
        shutil.copyfile(PROJECT / "tools" / "catalog.py", self.tool)
        self.content = shutil.copytree(PROJECT / "src" / "content", root / "src" / "content")
        self.lock = self.content / "catalog.lock.json"
        self.profile = self.content / "profile_data.h"
        # Each case compares its own edit, independent of formatting in the working tree.
        self.lock.write_text(self.check("--describe"), encoding="utf-8")

    def check(self, *options: str, error: str | None = None) -> str:
        before = self.lock.read_bytes()
        result = subprocess.run(
            [sys.executable, "-B", self.tool, *options], capture_output=True, text=True
        )
        self.assertEqual(self.lock.read_bytes(), before, "tool modified the manifest")
        self.assertEqual(result.returncode, 0 if error is None else 1, result.stderr)
        if error:
            self.assertIn(error, result.stderr)
        return result.stdout

    def test_line_endings_do_not_change_identity(self) -> None:
        source = self.profile.read_text(encoding="utf-8")
        self.profile.write_bytes(source.replace("\n", "\r\n").encode())
        self.check()
        described = json.loads(self.check("--describe"))
        self.assertEqual(described, json.loads(self.lock.read_bytes()))

    def test_comment_changes_only_the_file_hash(self) -> None:
        table = self.content / "tables" / "campaign" / "cabins.inc"
        with table.open("a", encoding="utf-8") as stream:
            stream.write("/* comment */\n")
        self.check("--ids-only")
        self.check(error="tables/campaign/cabins.inc")

    def test_profile_tracks_its_own_rules(self) -> None:
        path = self.content / "overhauls" / "inferno" / "doors.inc"
        path.write_bytes(path.read_bytes().replace(b"\n", b"\r\n"))
        self.check()
        with path.open("a", encoding="utf-8") as stream:
            stream.write("/* a new binding */\n")
        self.check(error="overhauls/inferno: expected registry")

    def test_report_added_and_missing_files(self) -> None:
        table = self.content / "tables" / "campaign" / "cabins.inc"
        table.rename(table.with_name("different.inc"))
        self.check(error="tables/campaign/different.inc")
        self.check(error="tables/campaign/cabins.inc")

    def test_ids_only_still_checks_schema_tags(self) -> None:
        manifest = json.loads(self.lock.read_bytes())
        manifest["schemas"]["REEL_TABLE"] = "different"
        self.lock.write_text(json.dumps(manifest), encoding="utf-8")
        self.check("--ids-only", error="REEL_TABLE")

    def test_wire_and_printable_identity_must_agree(self) -> None:
        source = self.profile.read_text(encoding="utf-8")
        source, changed = re.subn(
            r'(#define TD_GAMEPLAY_HEX ")([0-9a-f])',
            lambda match: match[1] + ("0" if match[2] != "0" else "1"),
            source,
        )
        self.assertEqual(changed, 1)
        self.profile.write_text(source, encoding="utf-8")
        self.check("--describe", error="textual and wire identifiers disagree")

    def test_cannot_describe_missing_schema(self) -> None:
        # Only modifies the disposable copy in the test directory.
        table = self.content / "tables" / "campaign" / "reels.inc"
        table.rename(table.with_suffix(".disabled"))
        self.check("--describe", error="missing schemas: REEL_TABLE")

    def test_malformed_lock_is_not_a_match(self) -> None:
        manifest = json.loads(self.lock.read_bytes())
        manifest["files"] = []
        self.lock.write_text(json.dumps(manifest), encoding="utf-8")
        self.check(error="invalid catalog manifest: files")


if __name__ == "__main__":
    unittest.main()
