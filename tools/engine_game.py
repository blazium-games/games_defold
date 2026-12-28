"""Build a small game with this extension and run it on Linux or Windows without a screen, next to a local server.

The server answers in place of the service: the named hosts must point to 127.0.0.1 (/etc/hosts), so nothing
reaches the service. Port 443 must be free and allowed.
"""

import argparse
import configparser
from http.server import ThreadingHTTPServer
import os
from pathlib import Path
import shutil
import socket
import ssl
import subprocess
from tempfile import TemporaryDirectory
from threading import Thread
import time

from build_consumer import dependency_url
from package import ROOT


def arguments(description):
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("bob", type=Path)
    parser.add_argument("certificate", type=Path, help="PEM with key and certificate for the local server")
    parser.add_argument("--strangers", action="store_true", help="The game knows only the usual authorities, so it must refuse the local server")
    return parser.parse_args()


def play(args, title, service, hosts, folder, samples=(), quits=False, extra_run=None, on_hello=None):
    """Runs tests/<folder> until it prints "TEST end" and gives back what it printed. With quits, it ends itself.

    The game checks the certificate of the server, as the README asks for.
    """
    for host in hosts:
        if socket.gethostbyname(host) != "127.0.0.1":
            raise SystemExit(f"Point {host} to 127.0.0.1 first")

    with dependency_url() as url, TemporaryDirectory(prefix="blazium-game-") as tmp:
        project = Path(tmp) / "project"
        shutil.copytree(ROOT / "tests" / folder, project / folder)
        (project / "example").mkdir()
        for sample in samples:
            shutil.copy(ROOT / "example" / sample, project / "example")
        settings = configparser.ConfigParser()
        settings.read_dict({
            "project": {"title": title, "version": "1.0.0", "dependencies#0": url},
            "bootstrap": {"main_collection": f"/{folder}/main.collectionc"},
            "input": {"game_binding": "/blazium_games/bug_form/bug_form.input_bindingc"},
        })
        if args.strangers:
            settings["network"] = {"ssl_certificates": "/builtins/ca-certificates/cacert.pem"}
        else:
            settings["network"] = {"ssl_certificates": "/local.pem"}
            own = args.certificate.read_text()
            # Defold reads one byte more than the file has, and needs a zero there. Large files get zeroed memory.
            (project / "local.pem").write_text(own[own.index("-----BEGIN CERTIFICATE"):] + "\n" * 3_000_000)
        with (project / "game.project").open("w", encoding="utf-8") as output:
            settings.write(output)
        target = "x86_64-win32" if os.name == "nt" else "x86_64-linux"
        subprocess.run([
            "java", "-jar", str(args.bob.resolve()), "--platform", target, "--architectures", target,
            "--variant", "headless", "--build-server", "https://build.defold.com", "resolve", "build",
        ], cwd=project, check=True)
        engine = project / "build" / target / ("dmengine.exe" if os.name == "nt" else "dmengine")
        engine.chmod(0o755)
        shutil.copy(next(project.glob("build/**/ssl_keys.pem")), engine.parent)  # where a bundle has it

        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(args.certificate)
        context.sni_callback = on_hello
        log = Path(tmp) / "log.txt"
        with ThreadingHTTPServer(("127.0.0.1", 443), service) as server, log.open("wb") as output:
            server.daemon_threads = True
            server.socket = context.wrap_socket(server.socket, server_side=True)
            Thread(target=server.serve_forever, daemon=True).start()
            game = subprocess.Popen([str(engine), "build/default/game.projectc"], cwd=project, stdout=output, stderr=subprocess.STDOUT,
                                    env={**os.environ, "BLAZIUM_STORAGE_DIR": tmp})
            end = time.time() + 90
            while time.time() < end and game.poll() is None and "TEST end" not in log.read_text(errors="replace"):
                time.sleep(0.2)
            if quits:
                try:
                    game.wait(10)
                except subprocess.TimeoutExpired:
                    pass
            time.sleep(1)
            code = game.poll()
            if code is None:
                game.kill()
                game.wait(10)
            if extra_run and code == 0:
                extra_run(engine, project, context, tmp, log.read_text(errors="replace"))
            server.shutdown()
        text = log.read_text(errors="replace")
        print(text)
        if code != (0 if quits else None) or "TEST end" not in text or "ERROR:SCRIPT" in text:
            raise SystemExit(f"The game did not get all answers, or ended wrong ({code})")
        if "SSL verification enabled" not in text or "blazium_games: set network.ssl_certificates" in text:
            raise SystemExit("The game did not check the server")
        return text
