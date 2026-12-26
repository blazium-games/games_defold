# Blazium Games for Defold

Add Blazium Games to a project in the [official Defold editor](https://defold.com/download/). Defold builds and links the [native extension](https://defold.com/manuals/extensions/) through its build service. A standard installation and an internet connection are enough to try the example.

## Install

1. Open **game.project** and find **Project → Dependencies**.
2. Add the [latest release ZIP](https://github.com/blazium-games/games_defold/releases/latest/download/blazium-games.zip). To pin a release, use the link to `blazium-games.zip` under that [release](https://github.com/blazium-games/games_defold/releases). Until the first release, use the [main branch archive](https://github.com/blazium-games/games_defold/archive/refs/heads/main.zip) after the extension has landed.
3. Save, choose **Project → Fetch Libraries**, then **Project → Build**. The first build may take a little longer.

The dependency entry for a project with no other libraries is shown below. When editing by hand, use the next free number and keep the existing `[project]` section.

```ini
[project]
dependencies#0 = https://github.com/blazium-games/games_defold/releases/latest/download/blazium-games.zip
```

The Lua tables are available on startup. To check installation without an account or sending data, put this in a script. You can also open the included `game.project` and build the [example](example/example.script).

```lua
function init(self)
    assert(type(blazium.games.report_bug) == "function")
    print("Blazium Games extension ready")
end
```

Projects moving from an engine with Blazium built in should switch to the official editor and remove any old local copy of `blazium_games` before adding the dependency. Keep existing Lua calls. The API includes `blazium.games`, `blazium.lobby`, `blazium.ice`, `blazium.sapi`, `blazium.service` and `blazium.set_listener`.

The extension uses the public Defold SDK. CI tests Defold 1.14.2. Analytics and guest bug reports use game and build identifiers. Desktop launcher features use the optional `blazium_api64.dll` or `libblazium_api.so` when available. On HTML5, the Blazium play page provides `window.Blazium` and the token endpoint. Scoped tokens stay on the current HTTPS game page under `play.blazium.online` or the current Discord activity proxy. A standalone browser page cannot supply player account features without that host.

## Analytics, persistent queue and Lua tables

All `blazium.games` calls accept native Lua tables (and keep raw JSON strings working for backward compatibility).

```lua
blazium.games.configure_analytics({
    app_id = "GAME_UID",
    build_id = "BUILD_UID",
    app_version = "1.0.0",
})

-- Use the player's actual choice from your consent screen.
blazium.games.set_consent(player_accepted_analytics == true)
blazium.games.start_session()
blazium.games.level_start({ level = "1-1", world = "forest" })
blazium.games.level_complete({ level = "1-1", score = 420, seconds = 32 })
blazium.games.track("boss_killed", { boss = "dragon" })
blazium.games.flush()
```

- `queue_event` and all typed event calls (`track`, `level_start`, `level_complete`, `level_fail`, `currency_earned`, `currency_spent`, `item_acquired`, `item_used`, `match_start`, `match_end`, `tutorial_step`, `ui_action`, `purchase`, `ad_event`, `error_event`, `screen`, `start_session`, `end_session`) write to a bounded disk-backed queue (`analytics_queue.jsonl`, up to 5 MiB / 7 days, dropping free events before sessions and purchases) and deliver batches to `POST /api/v1/public/events` with `X-App-Id`, `X-Build-Id`, and `partial: true`.
- Nothing is stored or sent before `set_consent(true)`, and nothing after a refusal. With `require_consent = false` in `configure_analytics`, events without an install id are sent until the player answers. Use that only where the law and your privacy policy allow it.
- After `set_consent(true)`, a random 32-character hex `install_id` is saved in `analytics_state.json` and reused across restarts so multiple launches of the game count as one player. Calling `set_consent(false)` or `delete_my_data()` empties the queue and deletes the saved `install_id`.
- On desktop and phones the queue is sent once a minute, when it holds 50 events, and when the game calls `flush`. `flush` returns at once: `sending` is the number of events on their way, and they stay in the queue until the service has answered.
- When the service answers that reports are off for the project (403, code 4033), the queue is emptied and nothing more is stored or sent until the next start of the game. Event calls then return `queued = false` with `reason = "reporting_off"`.

### Test mode

The Defold editor runs a debug engine. There, each event is sent at once as a test, and the console says what the service thinks of it:

```
[Blazium test] level_complete: accepted, but level_complete has no field scroe. Did you mean score?
```

- Tests do not count as players. A debug bundle also runs in test mode.
- Call `configure_analytics` with `editor_test = false` to turn it off. The events of a debug engine still do not count as players.
- The events still need the `app_id` and `build_id`, and the player's consent.
- In the browser, the page's SDK sends the events. Test mode there is `editor_test: true` of that SDK.

## Bug reports

```lua
blazium.games.report_bug({
    message = "The door on level 3 does not open",
    log = last_log_lines,                 -- optional, the end is kept when it is over 512 KiB
    screenshot_path = "/path/to/shot.png" -- optional PNG, JPEG or WebP
})
-- Ask each frame until pending is false.
local result = json.decode(blazium.games.bug_report_result())
if result.ok and not result.data.pending then
    print(result.data.state, result.data.bug_uid, result.data.screenshot_missing)
end
```

- The call returns at once. `bug_report_result` answers with `state` (`none`, `sending`, `sent` or `failed`), `pending`, `report_id`, `bug_uid` when it was sent, and `code`, `message` and `retryable` when it was not.
- `screenshot_missing` says why the picture was left out. It is empty when nothing was left out. The report itself is still sent.
- To send a failed report again, call `report_bug` with the same values and its `report_id`. The service then keeps one ticket. The launcher does not take a `report_id` yet.
- The launcher's library is used when `init` succeeded. Without it the report goes to the service: for the signed-in player, or for a guest with the `app_id` and `build_id` from `configure_analytics`. `restore_session` takes `game_uid` when `configure_analytics` was not called.
- A picture may be 32 MiB for a signed-in player and 2 MiB for a guest or in the browser.

## Build and test the extension

The CMake tests exercise the portable client, Lua bindings, queue and report sender with local fixtures. They need C++17 and CMake 3.16 or newer.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

To test the distribution, use Python 3.11 or newer, Git, Java 25 and [Bob 1.14.2](https://github.com/defold/defold/releases/tag/1.14.2). The following commands run from this checkout on Linux.

```bash
python3 tools/package.py
python3 -m unittest discover -s tests -p test_package.py
python3 tools/build_consumer.py /path/to/bob.jar x86_64-linux --smoke
```

The package script uses tracked files. It includes the example for people opening the ZIP directly. Defold imports only `blazium_games/` when a project uses the ZIP as a library. The consumer test serves the ZIP on loopback, fetches it in a clean project and builds with Defold's cloud service. The Linux smoke test launches the headless game and verifies the Lua bindings without sending a report.

## Releases

CI builds the ZIP once, checks its SHA-256 digest and uses that same artifact for Linux, Windows, macOS, iOS, Android and both WebAssembly targets. Only the Linux test launches the game. The mobile builds check compilation and linking without signing or store submission.

To release, update `project.version` in `game.project` and land the change on `main`. Push a matching version tag such as `v1.0.0` on that commit. Once all checks pass, the release job publishes the tested ZIP and checksum to GitHub Releases.
