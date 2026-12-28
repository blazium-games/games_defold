"""Call the Scripted API from a real engine on Linux, without a screen.

A server on this computer answers in place of the service. api.blazium.online and sapi.blazium.online must
point to 127.0.0.1 (/etc/hosts), so nothing reaches the service. Port 443 must be free and allowed.
"""

import argparse
import configparser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
import shutil
import socket
import ssl
import subprocess
from tempfile import TemporaryDirectory
from threading import Lock, Thread
import time

from build_consumer import dependency_url
from package import ROOT

GAME = "11111111-1111-4111-8111-111111111111"
lock = Lock()
requests = []


class Service(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def answer(self):
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode()
        with lock:
            requests.append((self.command, self.path, {name.lower(): value for name, value in self.headers.items()}, body))
            tries = sum(path == self.path for _, path, _, _ in requests)
        if self.path == f"/api/v1/private/games/{GAME}/tokens":
            time.sleep(0.5)
            self.reply(200, {"success": True, "data": {"ok": True, "token": "scoped-1", "expires_in": 600}})
            return
        logic = self.path.removeprefix(f"/v1/{GAME}/").split("?")[0]
        if logic == "score" and tries == 1:
            # What our host sends in place of the service's 503.
            self.reply(504, "<html>Gateway Timeout</html>", {"x-do-orig-status": "503"})
        elif logic == "score":
            time.sleep(1)
            self.reply(200, {"best": 1200})
        elif logic == "broken":
            self.reply(500, {"error": {"key": "script_error", "message": "request r1"}})
        elif logic == "coins" and tries == 1:
            self.reply(429, "", {"Retry-After": "2"})
        elif logic == "coins":
            self.reply(422, {"error": {"key": "not_enough_coins", "message": "You need 5 more"}})
        elif logic == "slow" and tries == 1:
            time.sleep(20)  # longer than the game waits
            self.close_connection = True
        elif logic == "large":
            self.reply(200, {"text": "x" * 1_500_000})
        elif logic == "submit_score":
            self.reply(200, {"best": 9000})
        else:
            self.reply(200, {"logic": logic})

    do_GET = do_POST = do_DELETE = answer

    def reply(self, status, answer, headers=None):
        data = (answer if isinstance(answer, str) else json.dumps(answer)).encode()
        self.send_response(status)
        for name, value in (headers or {}).items():
            self.send_header(name, value)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        try:
            self.wfile.write(data)
        except OSError:
            pass  # the game stopped reading

    def log_message(self, *args):
        pass


def sent(logic):
    return [request for request in requests if request[1].split("?")[0] == f"/v1/{GAME}/{logic}"]


def check(text):
    answers = {name: (int(frame), json.loads(answer)) for name, frame, answer in re.findall(r"TEST (\w+) frame (\d+) (\{.*\})", text)}
    data = {name: answer.get("data") for name, (_, answer) in answers.items()}
    errors = {name: answer.get("error") for name, (_, answer) in answers.items()}
    assert "TEST lobby not_supported" in text and "TEST login not_supported" in text, text
    assert "The score arrived. Best score: 9000" in text, "the sample"

    tokens = [request for request in requests if request[1].endswith("/tokens")]
    assert len(tokens) == 1 and tokens[0][2]["authorization"] == "Bearer login-1" and json.loads(tokens[0][3]) == {"audience": "sapi"}, tokens
    calls = [request for request in requests if request[1].startswith("/v1/")]
    assert not any("login-1" in json.dumps(request) for request in calls), "the login went to the Scripted API"

    score = sent("score")
    assert data["score"]["status"] == 200 and data["score"]["body"] == {"best": 1200}, answers["score"]
    assert answers["score"][0] >= 30, f"the game stood still: {answers['score']}"
    assert len(score) == 2 and len({request[2]["idempotency-key"] for request in score}) == 1, score
    assert score[0][2]["authorization"] == "Bearer scoped-1" and score[0][2]["x-blazium-channel"] == "beta", score
    assert score[0][2]["content-type"] == "application/json" and json.loads(score[0][3]) == {"score": 1200, "tags": ["a", "b"]}, score

    assert errors["broken"]["code"] == "SERVER_ERROR" and errors["broken"]["key"] == "script_error" and len(sent("broken")) == 1, answers["broken"]
    assert errors["coins"]["key"] == "not_enough_coins" and errors["coins"]["status"] == 422 and len(sent("coins")) == 2, answers["coins"]
    assert data["slow"]["body"] == {"logic": "slow"} and len(sent("slow")) == 2, answers["slow"]
    assert errors["large"]["code"] == "SERVER_ERROR" and len(sent("large")) == 1, answers["large"]
    remove = sent("remove")
    assert data["remove"]["status"] == 200 and remove[0][:2] == ("DELETE", f"/v1/{GAME}/remove?slot=2") and "idempotency-key" in remove[0][2], remove
    opened = sent("open")
    assert data["open"]["status"] == 200 and "authorization" not in opened[0][2] and "idempotency-key" not in opened[0][2], opened


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bob", type=Path)
    parser.add_argument("certificate", type=Path, help="PEM with key and certificate for the local server")
    args = parser.parse_args()
    for host in ("api.blazium.online", "sapi.blazium.online"):
        if socket.gethostbyname(host) != "127.0.0.1":
            raise SystemExit(f"Point {host} to 127.0.0.1 first")

    with dependency_url() as url, TemporaryDirectory(prefix="blazium-sapi-") as tmp:
        project = Path(tmp) / "project"
        shutil.copytree(ROOT / "tests/sapi", project / "sapi")
        (project / "example").mkdir()
        shutil.copy(ROOT / "example/scripted_api.script", project / "example")
        settings = configparser.ConfigParser()
        settings.read_dict({
            "project": {"title": "Scripted API test", "version": "1.0.0", "dependencies#0": url},
            "bootstrap": {"main_collection": "/sapi/main.collectionc"},
            "input": {"game_binding": "/blazium_games/bug_form/bug_form.input_bindingc"},
        })
        with (project / "game.project").open("w", encoding="utf-8") as output:
            settings.write(output)
        subprocess.run([
            "java", "-jar", str(args.bob.resolve()), "--platform", "x86_64-linux", "--architectures", "x86_64-linux",
            "--variant", "headless", "--build-server", "https://build.defold.com", "resolve", "build",
        ], cwd=project, check=True)
        engine = project / "build/x86_64-linux/dmengine"
        engine.chmod(0o755)

        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(args.certificate)
        log = Path(tmp) / "log.txt"
        with ThreadingHTTPServer(("127.0.0.1", 443), Service) as server, log.open("wb") as output:
            server.daemon_threads = True
            server.socket = context.wrap_socket(server.socket, server_side=True)
            Thread(target=server.serve_forever, daemon=True).start()
            game = subprocess.Popen([str(engine), "build/default/game.projectc"], cwd=project, stdout=output, stderr=subprocess.STDOUT,
                                    env={**os.environ, "BLAZIUM_STORAGE_DIR": tmp})
            end = time.time() + 90
            while time.time() < end and game.poll() is None and "TEST end" not in log.read_text(errors="replace"):
                time.sleep(0.2)
            time.sleep(1)
            running = game.poll() is None
            game.kill()
            game.wait(10)
            server.shutdown()
        text = log.read_text(errors="replace")
        print(text)
        if not running or "TEST end" not in text or "ERROR:SCRIPT" in text:
            raise SystemExit("The game did not get all answers")
        check(text)
        print("Scripted API ok")


if __name__ == "__main__":
    main()
