#!/usr/bin/env python3
"""Copy the engine library into the blazium-games Defold fork and open a pull request.

The destination is only blazium-games/defold, base branch blazium.
This script refuses defold/defold.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

OFFICIAL = "defold/defold"
FORK = "blazium-games/defold"
BASE = "blazium"


def run(cmd: list[str], cwd: Path | None = None, check: bool = True) -> subprocess.CompletedProcess[str]:
    print("+", " ".join(cmd))
    return subprocess.run(cmd, cwd=cwd, check=check, text=True, capture_output=True)


def refuse(repo: str) -> None:
    normalized = repo.strip().lower().removesuffix(".git")
    if normalized.endswith(OFFICIAL) or normalized == OFFICIAL:
        raise SystemExit(f"refusing to touch {OFFICIAL}")


def patch_text(path: Path, old: str, new: str) -> None:
    text = path.read_text(encoding="utf-8")
    if new in text:
        return
    if old not in text:
        raise SystemExit(f"anchor missing in {path}")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")


def patch_build_input(path: Path) -> None:
    text = path.read_text(encoding="utf-8")
    if '"BlaziumGamesExt"' not in text:
        text = text.replace(
            '"LiveUpdateExt",\n',
            '"LiveUpdateExt",\n                "BlaziumGamesExt",\n',
            1,
        )
    lines = []
    for line in text.splitlines(keepends=True):
        if "blazium_games" in line:
            lines.append(line)
            continue
        if '"liveupdate", "liveupdate.lib"' in line:
            line = line.replace(
                '"liveupdate", "liveupdate.lib", "libliveupdate.lib",',
                '"liveupdate", "liveupdate.lib", "libliveupdate.lib", "blazium_games", "blazium_games.lib", "libblazium_games.lib", "blazium_games_null",',
                1,
            )
        elif '"liveupdate"' in line:
            line = line.replace('"liveupdate"', '"liveupdate", "blazium_games"', 1)
        lines.append(line)
    path.write_text("".join(lines), encoding="utf-8")


def wire(fork: Path) -> None:
    root = Path(__file__).resolve().parents[1]
    source = root / "engine" / "blazium_games"
    dest = fork / "engine" / "blazium_games"
    if dest.exists():
        shutil.rmtree(dest)
    shutil.copytree(source, dest)

    cmake = fork / "CMakeLists.txt"
    patch_text(cmake, "  liveupdate\n", "  liveupdate\n  blazium_games\n")

    defold_cmake = fork / "scripts" / "cmake" / "defold.cmake"
    patch_text(defold_cmake, "  liveupdate\n", "  liveupdate\n  blazium_games\n")

    libs = fork / "scripts" / "cmake" / "functions_libs.cmake"
    patch_text(libs, "  liveupdate\n  liveupdate_null\n", "  liveupdate\n  liveupdate_null\n  blazium_games\n  blazium_games_null\n")

    engine = fork / "engine" / "engine" / "CMakeLists.txt"
    patch_text(engine, "set(ENGINE_EXTRA_LIBS crashext liveupdate ", "set(ENGINE_EXTRA_LIBS crashext liveupdate blazium_games ")
    patch_text(
        engine,
        "  DefaultSoundDevice AudioDecoderWav CrashExt LiveUpdateExt\n",
        "  DefaultSoundDevice AudioDecoderWav CrashExt LiveUpdateExt BlaziumGamesExt\n",
    )
    patch_text(
        engine,
        "set(ENGINE_WEB_LIBS library_sys.js library_script.js library_render.js)\n",
        "set(ENGINE_WEB_LIBS library_sys.js library_script.js library_render.js library_blazium_games.js)\n",
    )

    patch_build_input(fork / "share" / "extender" / "build_input.yml")

    docs = fork / "engine" / "docs" / "CMakeLists.txt"
    docs_text = docs.read_text(encoding="utf-8")
    if "blazium_games" not in docs_text:
        docs.write_text(docs_text + '\ndocs_add_inputs("engine/blazium_games/src" "")\n', encoding="utf-8")

    workflow = root / "tools" / "blazium-module.yml"
    dest_workflow = fork / ".github" / "workflows" / "blazium-module.yml"
    dest_workflow.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(workflow, dest_workflow)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--fork", required=True, help="checkout of blazium-games/defold")
    parser.add_argument("--apply-only", action="store_true")
    args = parser.parse_args()
    fork = Path(args.fork).resolve()
    remote = run(["git", "remote", "get-url", "origin"], cwd=fork).stdout.strip()
    refuse(remote)
    if FORK not in remote.replace(":", "/"):
        raise SystemExit(f"origin is {remote}, expected {FORK}")
    head = run(["git", "rev-parse", "--abbrev-ref", "HEAD"], cwd=fork).stdout.strip()
    if head == "dev" and "defold/defold" in remote:
        raise SystemExit("refusing to commit on upstream dev")
    wire(fork)
    if args.apply_only:
        return 0
    sha = run(["git", "-C", str(Path(__file__).resolve().parents[1]), "rev-parse", "--short", "HEAD"]).stdout.strip()
    branch = f"module/{sha}"
    run(["git", "checkout", "-B", branch], cwd=fork)
    run(["git", "add", "engine/blazium_games", "CMakeLists.txt", "scripts/cmake/defold.cmake", "scripts/cmake/functions_libs.cmake", "engine/engine/CMakeLists.txt", "share/extender/build_input.yml", "engine/docs/CMakeLists.txt", ".github/workflows/blazium-module.yml"], cwd=fork)
    status = run(["git", "status", "--porcelain"], cwd=fork).stdout.strip()
    if not status:
        print("nothing to sync")
        return 0
    run(["git", "commit", "-m", f"Sync blazium_games engine library {sha}"], cwd=fork)
    run(["git", "push", "-u", "origin", branch], cwd=fork)
    existing = run(["gh", "pr", "list", "--repo", FORK, "--head", branch, "--json", "url", "--jq", ".[0].url"], cwd=fork, check=False)
    if existing.stdout.strip():
        print(existing.stdout.strip())
        return 0
    body = (
        "Copies the native blazium_games engine library into this fork and links BlaziumGamesExt.\n\n"
        "This pull request targets blazium-games/defold only.\n"
    )
    opened = run(["gh", "pr", "create", "--repo", FORK, "--base", BASE, "--head", branch, "--title", f"Sync blazium_games {sha}", "--body", body], cwd=fork)
    print(opened.stdout.strip())
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except subprocess.CalledProcessError as exc:
        sys.stderr.write(exc.stderr or exc.stdout or str(exc))
        raise SystemExit(exc.returncode)
