# Blazium Games on Defold, Unity, Unreal, and the web host

The play page injects `blazium-sdk.js` and exposes `window.Blazium`. Games do not ship that file. A pack that contains `blazium-sdk.js`, `play.js`, `bug.js`, or a `blazium/token` path is rejected for engines that are page-scanned (`web`, including Defold, and Phaser).

## Desktop and HTML5

Desktop Defold loads `blazium_api64.dll` (Windows) or `libblazium_api.so` (Linux) with `LoadLibrary` / `dlopen`. If that library is missing, calls that need it return `library_not_loaded`. Scripted API calls on desktop use HTTPS and retry statuses 429, 500, 502, 503, and 0, at most 3 retries. Live lobby ops encode the websocket envelope (`v`, `id`, `ts`, `layer`, `op`, `lobby`, `payload`).

HTML5 calls `window.Blazium.godotCall`. Tokens are `POST /blazium/token` with audience `sapi` or `lobby` only. The URL is `https://{origin}/blazium/token`, or `https://{app_id}.discordsays.com/.proxy/blazium/token` when a Discord application id is set. `admin` and `server` return `bad_audience`. A page without `window.Blazium` returns `NO_HOST`.

These calls return `NOT_SUPPORTED` in the browser: logout, chat token, merge status, Steam, bugs, ownership, progress, patch notices, items, achievements, stats, events, standard events, server-key calls, `init_server`, and live lobby socket ops (`send_action`, `start_game`, `set_ready`, `kick`, `send_chat`, `get_lobby_data`).

Mapped host calls:

| Lua | Host |
| --- | --- |
| `games.start_login`, `service.prompt_sign_in` | `auth.promptSignIn` |
| `games.is_signed_in`, `games.refresh_session`, `games.restore_session` | `auth.getState` |
| `games.set_presence`, `games.apply_lobby_presence` | `social.setPresence` |
| `games.init`, `service.game_ready` | `lifecycle.ready` |
| `service.gameplay_start` | `lifecycle.gameplayStart` |
| `games.shutdown`, `service.gameplay_stop` | `lifecycle.gameplayStop` |
| `service.server_now` | `time.now` |
| `lobby.list_lobbies`, `lobby.subscribe_lobbies` | `lobby.config` |
| `lobby.leave_lobby`, `lobby.forget_session` | `lobby.forget` |
| `ice.fetch_ice`, `service.ice_servers` | `lobby.iceServers` |
| `service.lobby_token`, create/join | `lobby.token` or `POST /blazium/token` |
| `sapi.invoke`, `sapi.call_logic`, `sapi.get_public_config` | `sapi.call` |

`blazium.set_listener` receives `ready`, `auth.changed`, `lobby.credentials_invalidated`, `wallet.updated`, `focus.gained`, `focus.lost`, `lifecycle.visible`, `lifecycle.hidden`, `net.online`, `net.offline`, `overlay.changed`, `launch.intent`, `audio.host_mute`, and `lifecycle.fullscreen`.

Server Luau (`data.*`, `secrets.get`, `Lobby:kick` inside a pack, `std.*`) stays on the Scripted API and scripted lobby servers. The engine reaches that code with `blazium.sapi.invoke` and `blazium.lobby.send_action`. It does not embed the pack sandbox.

Results are `{ok:true,data}` or `{ok:false,error:{code,message,retryable}}`.

## Godot and Blazium

The C++ singleton `BlaziumGames` uses the same host on web exports. The export plugin copies `blazium_api64.dll` or `libblazium_api.so` only for Windows and Linux presets.

The GDScript addon does not autoload itself. Add this in Project Settings, Globals:

```
BlaziumBridge="*res://addons/blazium_games/blazium_service.gd"
```

On the web, Scripted API, lobby tokens, ICE, and `call_service` go through that node. Achievement, item, Steam, and dedicated-server calls return `NOT_SUPPORTED` and do not open `api.blazium.online`.

## Unity and Unreal

Unity WebGL uses `Plugins/WebGL/Blazium.jslib` beside `Plugins/x86_64`. `UNITY_WEBGL && !UNITY_EDITOR` routes `BlaziumApi`, `BlaziumUser`, `BlaziumLobby`, `BlaziumSapi.Call`, and `BlaziumPlayerSession` through the host. `BlaziumGameServer` and `VerifyPlayer` stay `NOT_SUPPORTED`.

Unreal in-page HTML5 and WebGPU use `FBlaziumWebBackend` and `Web/blazium_bridge.js` when `BLAZIUM_WEB` is set. Win64 and Linux keep the DLL. Pixel streaming is unchanged.

## Engine compile on the fork

`dmengine` is built on `blazium-games/defold`, branch `blazium`, by `.github/workflows/blazium-module.yml`:

```bash
python3 scripts/build.py --platform x86_64-linux --skip-docs --skip-builtins build_engine
python3 scripts/build.py --platform wasm-web --skip-docs --skip-builtins --skip-tests build_engine
```

The job exits if `DM_PACKAGES_URL` is unset. Bob and the Extender are not used as a stand-in. The registered engine test is `test_blazium_games`.

`tools/sync_defold_fork.py` copies `engine/blazium_games` into a checkout whose origin is `blazium-games/defold` and opens a pull request onto `blazium`. It refuses `defold/defold`.

Local portable tests, which do not link dmengine:

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Browser checklist

On a play page that loaded the SDK, these four calls should succeed or return a host error, and the fifth should be `NOT_SUPPORTED`:

1. Host init: `lifecycle.ready` (`blazium.games.init` or `service.game_ready`).
2. `sapi.call` (`blazium.sapi.invoke`).
3. `lobby.token` or `POST /blazium/token` with `{"audience":"lobby"}`.
4. `auth.promptSignIn` (`blazium.games.start_login`).
5. `blazium.games.unlock_achievement` returns `NOT_SUPPORTED`.

`godotCall` is synchronous in this bridge. A host that answers later returns `TIMEOUT`.

## Upload

Chauffeur `addfiles` sends `web_pack` and `export_targets` with the zip. `web_pack` is `browser` when omitted. Export targets are `playables`, `devvit`, `itch`, `newgrounds`, `yandex`, `crazygames`, `poki`, `meta`, and `gamedistribution`. A mini-game pack (`tiktok`, `douyin`, `wechat`) cannot set export targets.

Examples:

```yaml
# Defold
os: web
arch: wasm32
web_engine: web
web_version: "1"
web_variant: defold
web_pack: browser
```

```yaml
# Unity
os: web
arch: wasm32
web_engine: unity
web_version: "*"
web_variant: webgl
web_pack: browser
```

```yaml
# Unreal HTML5 (existing rows) or in-page WebGPU
os: web
arch: wasm32
web_engine: unreal
web_version: "5.9"
web_variant: webgpu
web_pack: browser
```

WebGPU pages are served with COOP/COEP. Pixel streaming is a different document and is not this pack.

Flags: `--web-pack browser` and `--export-targets itch,poki`.
