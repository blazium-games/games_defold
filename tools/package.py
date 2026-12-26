"""Create the dependency ZIP using only the public library, example and docs."""

import argparse
import configparser
import hashlib
import re
from pathlib import Path
import subprocess
from zipfile import ZipFile, ZipInfo


ROOT = Path(__file__).resolve().parents[1]
ARCHIVE = ROOT / "dist/blazium-games.zip"


def check_version(version, tag):
    if not re.fullmatch(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)", version):
        raise ValueError(f"Invalid game.project version {version!r}")
    if tag is not None and tag != f"v{version}":
        raise ValueError(f"Expected tag v{version}, received {tag!r}")


def package(tag=None):
    settings = configparser.ConfigParser()
    settings.read(ROOT / "game.project")
    check_version(settings["project"]["version"], tag)
    if settings["library"]["include_dirs"] != "blazium_games":
        raise SystemExit("Expected only blazium_games in library include_dirs")

    files = subprocess.check_output(
        ["git", "ls-files", "-z", "--", "game.project", "blazium_games/", "example/", "README.md", "LICENSE"],
        cwd=ROOT,
    ).decode().split("\0")
    files = sorted(filter(None, files))
    for required in ("game.project", "blazium_games/ext.manifest", "example/example.script"):
        if required not in files:
            raise SystemExit(f"Missing tracked file {required}")
    ARCHIVE.parent.mkdir(exist_ok=True)
    with ZipFile(ARCHIVE, "w") as archive:
        # Defold enumerates native extension directories, including in ZIP mounts.
        parents = {parent.as_posix() + "/" for file in files for parent in Path(file).parents if parent != Path(".")}
        for folder in sorted(parents):
            entry = ZipInfo(folder)
            entry.create_system = 3
            entry.external_attr = (0o40777 << 16) | 0x10
            entry.CRC = 0
            archive.mkdir(entry)
        for name in files:
            entry = ZipInfo(name)  # Stable timestamps for repeatable checksums.
            entry.create_system = 3
            entry.external_attr = 0o100644 << 16
            contents = (ROOT / name).read_bytes()
            # Keep this small source ZIP identical across zlib versions.
            archive.writestr(entry, contents)
    digest = hashlib.sha256(ARCHIVE.read_bytes()).hexdigest()
    ARCHIVE.with_suffix(".zip.sha256").write_text(f"{digest}  {ARCHIVE.name}\n", encoding="utf-8")
    print(f"{ARCHIVE} ({len(files)} files, SHA-256 {digest})")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag")
    package(parser.parse_args().tag)
