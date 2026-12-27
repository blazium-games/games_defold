"""Run the bug report form and the consent window in a real engine on a Linux screen: Xvfb, xdotool and ImageMagick.

A server on this computer takes the reports. api.blazium.online must point to 127.0.0.1 (/etc/hosts), so
nothing reaches the service. Port 443 must be free and allowed. Pictures of both go to dist/form.
"""

import argparse
import configparser
from email.parser import BytesParser
from email.policy import HTTP
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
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

PICTURES = ROOT / "dist/form"
reports = []
events = []


class Service(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        if self.path == "/api/v1/public/events":
            events.append(json.loads(body))
            self.reply(202, b'{"ok":true,"rejected":[]}')
            return
        form = BytesParser(policy=HTTP).parsebytes(b"Content-Type: " + self.headers["Content-Type"].encode() + b"\r\n\r\n" + body)
        parts = {part.get_param("name", header="content-disposition"): part.get_payload(decode=True) for part in form.iter_parts()}
        reports.append((self.path, dict(self.headers), parts))
        self.reply(201, b'{"data":{"bug_uid":"bug_42","status":"open"}}')

    def reply(self, status, answer):
        self.send_response(status)
        self.send_header("Content-Length", str(len(answer)))
        self.end_headers()
        self.wfile.write(answer)

    def log_message(self, *args):
        pass


class Game:
    def __init__(self, project, home, size, *config):
        engine = project / "build/x86_64-linux/dmengine"
        engine.chmod(0o755)
        self.log = home / f"log-{time.time_ns()}.txt"
        self.output = self.log.open("wb")
        self.process = subprocess.Popen(
            [str(engine), f"--config=display.width={size[0]}", f"--config=display.height={size[1]}", *config, "build/default/game.projectc"],
            cwd=project, stdout=self.output, stderr=subprocess.STDOUT, env={**os.environ, "BLAZIUM_STORAGE_DIR": str(home)},
        )

    def wait(self, line, count=1, seconds=30):
        end = time.time() + seconds
        while time.time() < end:
            text = self.log.read_text(errors="replace")
            if text.count(line) >= count:
                time.sleep(0.7)
                return
            if self.process.poll() is not None:
                break
            time.sleep(0.2)
        raise SystemExit(f"Expected {line!r}:\n{self.log.read_text(errors='replace')}")

    def stop(self):
        self.process.terminate()
        self.process.wait(10)
        self.output.close()


def do(action, *args):
    # The engine looks at the keys once a frame, so a slow frame misses a key that xdotool only taps.
    steps = [step for key in args for step in (("keydown", key), ("keyup", key))] if action == "key" else [(action, *args)]
    for step in steps:
        subprocess.run(["xdotool", *map(str, step)], check=True)
        time.sleep(0.15)
    time.sleep(0.25)


def picture(name):
    subprocess.run(["import", "-window", "root", str(PICTURES / f"{name}.png")], check=True)


def consent_window(project, home, name, size):
    """Never asked, then a yes, then the same game again, then a no from the settings."""
    game = Game(project, home, size, "--config=test.consent=1")
    game.wait("TEST asked")
    text = game.log.read_text(errors="replace")
    assert "TEST before unknown text 0 agreed false" in text and "TEST consent answered" not in text, text
    picture(f"{name}-6-consent")
    do("key", "Escape")  # does not count as an answer
    do("key", "Return")
    picture(f"{name}-7-consent-ticked")
    assert not events, events
    do("key", "Tab", "Tab", "Tab", "Return")
    game.wait("TEST consent answered true analytics true granted text 2 agreed true")
    end = time.time() + 20
    while not events and time.time() < end:
        time.sleep(0.2)
    text = game.log.read_text(errors="replace")
    game.stop()
    assert "the game got" not in text and "ERROR:SCRIPT" not in text and "ERROR:GUI" not in text, text
    assert events[0].get("sessions_agreed") is True and events[0]["events"][0]["event"] == "session_start", events

    game = Game(project, home, size, "--config=test.consent=1")
    game.wait("TEST consent answered false analytics true granted text 2 agreed true")
    game.stop()

    game = Game(project, home, size, "--config=test.consent=settings")
    game.wait("TEST asked")
    picture(f"{name}-8-consent-settings")
    do("key", "Tab", "Tab", "Return")
    game.wait("TEST consent answered true analytics false denied text 0 agreed false")
    game.stop()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bob", type=Path)
    parser.add_argument("certificate", type=Path, help="PEM with key and certificate for the local server")
    args = parser.parse_args()
    if socket.gethostbyname("api.blazium.online") != "127.0.0.1":
        raise SystemExit("Point api.blazium.online to 127.0.0.1 first")
    PICTURES.mkdir(parents=True, exist_ok=True)

    with dependency_url() as url, TemporaryDirectory(prefix="blazium-form-") as tmp:
        project = Path(tmp) / "project"
        shutil.copytree(ROOT / "tests/form", project / "form")
        settings = configparser.ConfigParser()
        settings.read_dict({
            "project": {"title": "Form test", "version": "1.0.0", "dependencies#0": url},
            "bootstrap": {"main_collection": "/form/main.collectionc"},
            "input": {"game_binding": "/blazium_games/bug_form/bug_form.input_bindingc"},
            "script": {"shared_state": "1"},
        })
        with (project / "game.project").open("w", encoding="utf-8") as output:
            settings.write(output)
        subprocess.run([
            "java", "-jar", str(args.bob.resolve()), "--platform", "x86_64-linux", "--architectures", "x86_64-linux",
            "--variant", "debug", "--build-server", "https://build.defold.com", "resolve", "build",
        ], cwd=project, check=True)

        for name, size in (("wide", (1360, 768)), ("narrow", (390, 844))):
            home = Path(tmp) / name
            home.mkdir()
            screen = subprocess.Popen(["Xvfb", ":77", "-screen", "0", f"{size[0]}x{size[1]}x24"])
            os.environ["DISPLAY"] = ":77"
            time.sleep(2)
            try:
                # Nothing listens on port 443: the report has to wait.
                game = Game(project, home, size)
                game.wait("TEST opened")
                time.sleep(2)
                if not list(home.glob("bug-picture-*")):
                    raise SystemExit("There is no picture of the game")
                do("mousemove", size[0] // 2, size[1] // 2)
                picture(f"{name}-1-open")
                do("type", "The door on level 3")
                do("key", "x", "BackSpace")
                do("key", "Return")
                do("type", "does not open.")
                picture(f"{name}-2-text")
                do("key", "Tab", "space")  # space does nothing on a checkbox: the game has no such action here
                do("key", "Return")        # the picture
                do("key", "Tab", "Return") # the details
                picture(f"{name}-3-ticked")
                do("key", "Tab", "Tab", "Return")
                game.wait("TEST answer saved")
                picture(f"{name}-4-saved")
                do("key", "Return")
                game.wait("TEST closed")
                game.wait("TEST opened", 2)
                time.sleep(1)
                do("key", "Escape")
                do("key", "Escape")
                game.wait("TEST closed", 2)
                text = game.log.read_text(errors="replace")
                # The first form has a text of the game, the second has none.
                labels = [line.split("TEST label ", 1)[1].strip() for line in text.splitlines() if "TEST label Send technical" in line]
                start = "Send technical details (time, engine, operating system and its version, window size, language, last log lines"
                if labels != [start + ", and a note from the game)", start + ")"]:
                    raise SystemExit(f"Wrong texts for the technical details: {labels}")
                game.stop()
                if "waiting 1" not in text or "the game got" in text or "ERROR:SCRIPT" in text or "ERROR:GUI" in text:
                    raise SystemExit(f"Expected one waiting report and no input for the game:\n{text}")
                if list(home.glob("bug-picture-*")):
                    raise SystemExit("The picture was not deleted")

                # The next start has a connection.
                context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                context.load_cert_chain(args.certificate)
                with ThreadingHTTPServer(("127.0.0.1", 443), Service) as server:
                    server.socket = context.wrap_socket(server.socket, server_side=True)
                    Thread(target=server.serve_forever, daemon=True).start()
                    reports.clear()
                    game = Game(project, home, size)
                    game.wait("TEST opened")
                    time.sleep(1)
                    path, headers, parts = reports[0]
                    assert path == "/api/v1/public/bugs" and len(reports) == 1, reports
                    assert parts["message"] == b"The door on level 3\ndoes not open.", parts["message"]
                    assert b"level: 3" in parts["log"] and b"last line of the game" in parts["log"] and b"Defold" in parts["log"]
                    assert parts["screenshot"].startswith(b"\xff\xd8\xff")
                    (PICTURES / f"{name}-sent-picture.jpg").write_bytes(parts["screenshot"])
                    # And one that goes at once, without the picture and the details.
                    do("type", "Second")
                    do("key", "Tab", "Tab", "Tab", "Tab", "Return")
                    game.wait("TEST answer sent bug_42")
                    picture(f"{name}-5-sent")
                    game.stop()
                    assert len(reports) == 2 and set(reports[1][2]) == {"message", "client_version", "os", "debug_build"}, reports[1:]
                    consent_home = Path(tmp) / f"{name}-consent"
                    consent_home.mkdir()
                    consent_window(project, consent_home, name, size)
                    events.clear()
                    server.shutdown()
                    print(name, "ok")
            finally:
                screen.terminate()
                screen.wait()


if __name__ == "__main__":
    main()
