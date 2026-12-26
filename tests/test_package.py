"""Release tags and dependency ZIP contract."""

import configparser
import hashlib
import unittest
from zipfile import ZipFile

from tools.package import ARCHIVE, check_version


class PackageTests(unittest.TestCase):
    def test_check_version(self):
        check_version("1.0.0", "v1.0.0")
        check_version("1.2.3", None)
        for version, tag in [("1.0.0", "v1.1.0"), ("1.0.0", "v1.0.0-rc"), ("1.2", None)]:
            with self.assertRaises(ValueError):
                check_version(version, tag)

    def test_dependency(self):
        self.assertEqual(
            hashlib.sha256(ARCHIVE.read_bytes()).hexdigest(),
            ARCHIVE.with_suffix(".zip.sha256").read_text().split()[0],
        )
        with ZipFile(ARCHIVE) as archive:
            settings = configparser.ConfigParser()
            settings.read_string(archive.read("game.project").decode())
            self.assertEqual(settings["library"]["include_dirs"], "blazium_games")
            self.assertIn("blazium_games/", archive.namelist())
            self.assertIn("blazium_games/src/core/", archive.namelist())
            self.assertIn("blazium_games/lib/web/library_blazium_games.js", archive.namelist())
            self.assertIn(b"BlaziumGamesExt", archive.read("blazium_games/ext.manifest"))
            for entry in archive.infolist():
                self.assertEqual(entry.create_system, 3, entry.filename)
                self.assertEqual(entry.date_time, (1980, 1, 1, 0, 0, 0), entry.filename)
                if entry.is_dir():
                    self.assertEqual(entry.external_attr, (0o40777 << 16) | 0x10, entry.filename)
                name = entry.filename
                self.assertTrue(name.startswith(("blazium_games/", "example/")) or name in {
                    "game.project", "README.md", "LICENSE",
                }, name)
