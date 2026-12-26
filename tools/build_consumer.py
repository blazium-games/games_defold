"""Build a clean Defold project whose only dependency is the packaged ZIP."""

import argparse
import configparser
from contextlib import contextmanager
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from threading import Thread
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

from package import ARCHIVE, ROOT


@contextmanager
def dependency_url():
    # Bob resolves HTTP(S) libraries. Serve only the output directory on loopback.
    handler = partial(SimpleHTTPRequestHandler, directory=ARCHIVE.parent)
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
        thread = Thread(target=server.serve_forever)
        thread.start()
        try:
            yield f"http://127.0.0.1:{server.server_port}/{ARCHIVE.name}"
        finally:
            server.shutdown()
            thread.join()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bob", type=Path)
    parser.add_argument("platform")
    parser.add_argument("--smoke", action="store_true", help="Run the Linux headless example on Linux")
    args = parser.parse_args()
    if args.smoke and args.platform != "x86_64-linux":
        parser.error("--smoke needs x86_64-linux")

    with dependency_url() as url, TemporaryDirectory(prefix="blazium-consumer-") as tmp:
        project = Path(tmp)
        shutil.copytree(ROOT / "example", project / "example")
        settings = configparser.ConfigParser()
        settings.read(ROOT / "game.project")
        settings.remove_section("library")
        settings["project"]["dependencies#0"] = url
        with (project / "game.project").open("w", encoding="utf-8") as output:
            settings.write(output)
        subprocess.run([
            "java", "-jar", str(args.bob.resolve()), "--platform", args.platform,
            "--architectures", args.platform, "--variant", "headless" if args.smoke else "release",
            "--build-server", "https://build.defold.com", "resolve", "build",
        ], cwd=project, check=True)
        # Bob names macOS targets "macos", while Extender uses "osx" for its output.
        engine = project / "build" / args.platform.replace("-macos", "-osx")
        if not (engine / "log.txt").is_file() or "BlaziumGamesExt" not in (engine / "log.txt").read_text(errors="replace"):
            raise SystemExit("Expected a custom engine from the Defold build service")
        if args.smoke:
            executable = engine / "dmengine"
            executable.chmod(0o755)
            result = subprocess.run(
                [str(executable), "--config=blazium.smoke_test=1", "build/default/game.projectc"],
                cwd=project, timeout=30, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
            )
            print(result.stdout)
            result.check_returncode()
            if "Blazium Games extension ready" not in result.stdout:
                raise SystemExit("The game did not find the extension")


if __name__ == "__main__":
    main()
