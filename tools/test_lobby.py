"""Create, use and lose a lobby from a real engine on Linux or Windows, without a screen.

A server on this computer answers in place of the service. api.blazium.online and lobby.blazium.online must
point to 127.0.0.1 (/etc/hosts), so nothing reaches the service. Port 443 must be free and allowed.
"""

import base64
import hashlib
from http.server import BaseHTTPRequestHandler
import json
import re
import struct
import os
import subprocess
from threading import Event, Lock
import time

from engine_game import arguments, play

GAME = "11111111-1111-4111-8111-111111111111"
LONG = "ü" * 150_000
lock = Lock()
requests = []
connections = []  # one list for each: what the game sent


def frame(first, data=b""):
    size = len(data)
    if size < 126:
        head = bytes([first, size])
    elif size < 65536:
        head = bytes([first, 126]) + struct.pack(">H", size)
    else:
        head = bytes([first, 127]) + struct.pack(">Q", size)
    return head + data


class Service(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        with lock:
            requests.append((self.path, self.headers["Authorization"], body))
        if self.path.endswith("/tokens"):
            self.reply(200, {"data": {"token": "scoped-1", "expires_in": 600}})
        else:
            self.reply(202, {"data": {"ticket": f"ticket-{len(requests)}"}})

    def do_GET(self):
        with lock:
            got = []
            connections.append(got)
            number = len(connections)
        assert self.path == "/" and self.headers["Host"] == "lobby.blazium.online" and self.headers["Upgrade"].lower() == "websocket", self.headers
        self.close_connection = True
        if number == 3:
            self.reply(403, {})
            return
        time.sleep(1)  # the game goes on in the meantime
        key = self.headers["Sec-WebSocket-Key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", base64.b64encode(hashlib.sha1(key.encode()).digest()).decode())
        self.end_headers()
        while True:
            head = self.rfile.read(2)
            if len(head) < 2:
                got.append("cut")
                return
            assert head[1] & 0x80, "a game masks what it sends"
            size = head[1] & 0x7f
            if size == 126:
                size = struct.unpack(">H", self.rfile.read(2))[0]
            elif size == 127:
                size = struct.unpack(">Q", self.rfile.read(8))[0]
            mask = self.rfile.read(4)
            data = bytes(byte ^ mask[i % 4] for i, byte in enumerate(self.rfile.read(size)))
            if head[0] == 0x88:
                got.append(f"goodbye {struct.unpack('>H', data[:2])[0]}")
                return
            if head[0] == 0x8a:
                got.append("pong " + data.decode())
                continue
            assert head[0] == 0x81, head
            message = json.loads(data)
            got.append(message)
            if self.answer(number, message) == "cut":
                return

    def answer(self, number, message):
        op, payload = message["op"], message["payload"]
        if op == "auth":
            self.say({"id": message["id"], "ok": True, "payload": {"op": "authorized", "user_id": "peer-1"}})
        elif op == "create_lobby" and payload["lobby_type"] not in ("relay", "scripted"):
            # As the lobby server does: a game cannot make up a type.
            self.say({"id": message["id"], "ok": False, "err": {"code": "INVALID_PAYLOAD", "msg": "lobby_type is not accepted from the client"}})
        elif op in ("create_lobby", "join_lobby"):
            self.say({"id": message["id"], "ok": True, "payload": {"lobby_id": payload.get("lobby_id", f"L{number}"), "peers": ["peer-1"]}})
        elif op == "list_lobbies":
            self.say({"id": message["id"], "ok": True, "payload": {"lobbies": [{"lobby_id": "L5"}]}})
        elif op == "game_action" and payload["action_id"] == "cut":
            return "cut"
        elif op == "game_action":
            # A long message in three parts with a ping between them. The first cut is inside a letter.
            data = json.dumps({"op": "moved", "payload": {"text": LONG, "length": len(payload["params"]["text"])}}, ensure_ascii=False).encode()
            self.wfile.write(frame(0x01, data[:70001]) + frame(0x89, b"there?") + frame(0x00, data[70001:200000]) + frame(0x80, data[200000:]))

    def say(self, message):
        self.wfile.write(frame(0x81, json.dumps(message).encode()))

    def reply(self, status, answer):
        data = json.dumps(answer).encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass


def check(text):
    answers = {name: (int(frames), json.loads(answer)) for name, frames, answer in re.findall(r"TEST (\w+) frames (\d+) (\{.*\})", text)}
    heard = re.findall(r"TEST heard (.*)", text)

    # The login only buys a token, and the lobby server sees neither of them.
    assert [path for path, _, _ in requests] == [f"/api/v1/private/games/{GAME}/tokens", "/api/v1/private/lobbies"] \
        + [f"/api/v1/private/lobbies/{GAME}/join", "/api/v1/private/lobbies/" + GAME + "/join", "/api/v1/private/lobbies"], requests
    assert [login for _, login, _ in requests] == ["Bearer login-1"] + ["Bearer scoped-1"] * 4 and requests[0][2] == {"audience": "lobby"}, requests
    assert "login-1" not in json.dumps(connections) and "scoped-1" not in json.dumps(connections), connections

    assert len(connections) == 4, connections
    first, second, refused, last = connections
    assert first[0]["op"] == "auth" and first[0]["payload"]["ticket"] == "ticket-2", first[0]
    assert first[1]["op"] == "create_lobby" and first[1]["payload"]["lobby_type"] == "relay" and first[1]["payload"]["tags"] == {"mode": "fast"}, first[1]
    assert [part if isinstance(part, str) else part["op"] for part in first[2:]] == ["game_action", "pong there?", "leave_lobby", "goodbye 1000"], first
    assert first[2]["payload"]["params"]["text"] == "y" * 70_000, "a long text to the server"
    assert second[1]["op"] == "join_lobby" and second[1]["payload"] == {"game_uid": GAME, "lobby_id": "L5", "password": "pw"}, second
    assert refused == [] and last[-1] == "goodbye 1000", "the end of the game says goodbye"

    created = answers["created"]
    assert created[1]["data"]["lobby"] == "L1" and created[1]["data"]["peers"] == ["peer-1"], created
    assert created[0] >= 30, f"the game stood still: {created}"
    assert answers["joined"][1]["data"]["lobby"] == "L5" and answers["again"][1]["data"]["lobby"] == "L4", answers
    assert answers["refused"][1]["error"]["code"] == "NETWORK", answers["refused"]
    assert f"moved {len(LONG.encode())} 70000" in heard, heard
    assert [line for line in heard if line.startswith("closed")] == ["closed connection_lost L5"], heard


def slow_network(sock, name, ctx):
    """The first connection to the lobby waits three seconds for the first answer, as on a slow phone network."""
    if name == "lobby.blazium.online" and not connections:
        time.sleep(3)


def check_strangers(text):
    assert re.search(r'TEST created frames \d+ \{.*"code":"NETWORK"', text), text
    assert not requests and not connections, "the login went to a server that nobody knows"


def check_silent_lobby(engine, project, context, tmp, first_run):
    check(first_run)  # before the second game adds its own login and ticket requests
    # Let the API answer normally. When the lobby client connects, withhold the
    # server's first TLS response until the game has finished shutting down.
    accepted, release = Event(), Event()

    def pause_lobby(sock, name, ctx):
        if name == "lobby.blazium.online":
            (project / "lobby-accepted").touch()
            accepted.set()
            release.wait(10)

    (project / "silent-lobby").touch()
    context.sni_callback = pause_lobby
    with subprocess.Popen([str(engine), "build/default/game.projectc"],
                          cwd=project, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          env={**os.environ, "BLAZIUM_STORAGE_DIR": tmp}) as game:
        try:
            assert accepted.wait(15), "the game did not reach the silent lobby"
            start = time.monotonic()
            output, _ = game.communicate(timeout=2)
            elapsed = time.monotonic() - start
            assert game.returncode == 0 and b"TEST exit during handshake" in output and b"ERROR:SCRIPT" not in output, output
            # The game waited for the thread, and the thread did not wait for its ten seconds.
            assert b"SSLSocket mbedtls_ssl_handshake" in output and b"SSL handshake timeout" not in output, output
            print(f"Silent lobby shutdown in {elapsed:.3f}s")
        finally:
            if game.poll() is None:
                game.kill()
            release.set()
            context.sni_callback = None


def main():
    args = arguments(__doc__)
    text = play(args, "Lobby test", Service, ("api.blazium.online", "lobby.blazium.online"), "lobby", quits=True,
                extra_run=None if args.strangers else check_silent_lobby, on_hello=None if args.strangers else slow_network)
    if args.strangers:
        check_strangers(text)
    print("Lobby ok")


if __name__ == "__main__":
    main()
