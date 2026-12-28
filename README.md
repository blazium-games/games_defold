# Blazium Games for Defold

Add Blazium Games to a project in the [official Defold editor](https://defold.com/download/). Defold builds and links the [native extension](https://defold.com/manuals/extensions/) through its build service. A standard installation and an internet connection are enough to try the example.

## Install

1. Open **game.project** and find **Project → Dependencies**.
2. Add the [latest release ZIP](https://github.com/blazium-games/games_defold/releases/latest/download/blazium-games.zip). To pin a release, use the link to `blazium-games.zip` under that [release](https://github.com/blazium-games/games_defold/releases).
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

Projects moving from an engine with Blazium built in should switch to the official editor and remove any old local copy of `blazium_games` before adding the dependency. Keep existing Lua calls. The API includes `blazium.games`, `blazium.lobby`, `blazium.ice`, `blazium.sapi`, `blazium.service` and `blazium.set_listener`. Some of them work on HTML5 only, see below.

### Not on desktop and phones yet

These calls work on HTML5 only. On desktop and phones they send nothing, not even with the native library:

- `blazium.sapi`: every call ends with the error `NETWORK`.
- `send_action`, `send_chat`, `set_ready`, `kick`, `start_game` and `get_lobby_data` in `blazium.lobby`: nothing reaches the lobby, even when the call says `ok`.

With the native library on Windows or Linux you can call the Scripted API yourself. Ask for a token and use Defold's `http.request`:

```lua
local token = json.decode(blazium.games.request_scoped_token({ audience = "sapi" }))
if token.ok then
    local headers = {
        ["Authorization"] = "Bearer " .. token.data.token,
        ["Content-Type"] = "application/json",
        ["Idempotency-Key"] = "score-42-1", -- a new value for each write, the same one when you try it again
    }
    http.request("https://sapi.blazium.online/v1/GAME_UID/submit_score", "POST", function(self, id, response)
        print(response.status, response.response)
    end, headers, json.encode({ score = 1200 }))
end
```

The extension uses the public Defold SDK. CI tests Defold 1.14.2. Analytics and guest bug reports use game and build identifiers. Desktop launcher features use the optional `blazium_api64.dll` or `libblazium_api.so` when available. On HTML5, the Blazium play page provides `window.Blazium` and the token endpoint. Scoped tokens stay on the current HTTPS game page under `play.blazium.online` or the current Discord activity proxy. A standalone browser page cannot supply player account features without that host.

When `blazium.games.request_scoped_token` succeeds, the token is `result.data.token` on every platform. In version 1.0.0 it was `result.data.data.token` on desktop and phones, and that still works.

### Games with the native library

Put `blazium_api64.dll` or `libblazium_api.so` and your `game.blaze` next to the game, then call `blazium.games.init()` once. After that the library signs the player in, keeps the session and gives the tokens. Without the library, `start_login` does not work on desktop and phones.

- `start_login()` returns at once. Call `is_signed_in()` about twice a second: `result.data.signed_in` says when it is done. Until then `result.data.login` has the `state` and the `login_url` to show.
- `set_stat({ slug = "wins", value = 3 })`, `unlock_achievement({ slug = "first_win" })` and the other calls take the same names as the service.
- `not_supported` means that the library has no such function, and `library_too_old` that your copy misses one.
- Up to version 1.1.0 most of these calls failed with `library_not_loaded` although the library was there.

## Analytics, persistent queue and Lua tables

All `blazium.games` calls accept native Lua tables (and keep raw JSON strings working for backward compatibility).

```lua
blazium.games.configure_analytics({
    app_id = "GAME_UID",
    build_id = "BUILD_UID",
    app_version = "1.0.0",
})

-- Use the player's actual choice. The ready consent window below asks and keeps it for you.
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

- When the game closes normally, the extension ends the running session. If the game was killed, its next start sends that end with `ending = "recovered"`. A phone may end a game in the background without telling it: call `end_session` when the game goes there and `start_session` when it comes back.

### Consent window

A ready window for desktop and phones, with the same words as in Blazium Engine. Add `/blazium_games/consent_form/consent_form.go` to the collection that is always loaded, and open it with a message:

```lua
blazium.games.start_session()   -- nothing is stored or sent before a yes
msg.post("/consent_form#form", "open_consent_form", { privacy_policy_url = "https://example.com/privacy" })
```

- It opens only when it has to ask: the player never answered, or said yes to words that named less. Add `from_settings = true` for your settings menu. Then it always opens, and it can be closed without an answer.
- Nothing is ticked before the player does it. It posts `consent_form_closed` (`answered`, `analytics`) to the script that opened it, also when it did not have to ask.
- **Only a yes in this window makes a record of each play session.** A plain `set_consent(true)` does not, because it does not say which words the player read. The window sends `consent_text = 2` with the answer. Do not send that number from a window with other words.
- After such a yes, the events of the session go to the service with `sessions_agreed`. While the session runs, a sign of life goes with them once a minute. It names the session and the last `screen`, never the installation, and is not stored on the device. Tests and debug engines send none.
- A session that already runs when the player says yes ends, and a new one starts.
- It needs the same input actions as the [bug report form](#bug-report-form), and takes all input while it is open. `texts` and `colors` in the message replace those at the top of `consent_form.gui_script`. A translation must say the same as the English text.
- In the Blazium Games browser player, the consent window can open when play sessions are available. The browser remembers a yes to version 2 for this game when storage is available.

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
- If the player agreed to usage events and a play session runs, the report names that session. You can then see its events next to the ticket. Without that yes, and in a report that was saved for later, there is no session.

### Reports without a connection

`save_bug_report` keeps a report that ended with the code `NETWORK`. It takes the same table as `report_bug`; give it the `report_id` of the failed report. The extension sends it later: at the next start, after a sign-in or after another report that arrived.

- Up to five reports wait for up to seven days. After that they are deleted. A picture may be 2 MiB.
- A report goes only with the account of the player who wrote it. The file holds no session and no account name.
- `saved_bug_reports` answers with the number that is `waiting`. `clear_saved_bug_reports` deletes them.
- This does not work in the browser or in a game that the launcher's library serves.

## Bug report form

A ready form where the player writes what happened. Add `/blazium_games/bug_form/bug_form.go` to the collection that is always loaded, and open it with a message:

```lua
msg.post("/bug_form#form", "open_bug_form", {
    details = "level: 3",   -- optional, sent only with the technical details
    log = last_log_lines,   -- optional, sent only with the technical details
})
```

- Call `configure_analytics` first, or sign the player in, as for `report_bug`.
- The form takes a picture of the game before it opens, and shows it. **The picture and the technical details are off until the player ticks them, and nothing is sent before the player presses Send.**
- The technical details are the time, the engine, the operating system and its version, the window size, the language, and the `details` and `log` that you give. The form sends both as they are: it removes nothing. So give only lines that your game wrote itself, and leave out names of players and computers, user folders, email and network addresses, IDs, the graphics card, web addresses with a token, and passwords.
- When you give `details`, the checkbox also names "a note from the game" (the texts `details_note` and `details_log_note`).
- Without a connection the report is kept and sent later, as above.
- The form needs these actions in your input bindings: `touch`, `text`, `marked_text`, `backspace`, `enter`, `tab`, `shift`, `esc`, `up`, `down`, `left`, `right` and `press`. Copy them from `/blazium_games/bug_form/bug_form.input_binding`, or use that file. Mouse, touch, keyboard and gamepad work.
- While the form is open it takes all input that comes after its own `acquire_input_focus`. It does not pause the game: do that when you open it.
- It posts `bug_form_answer` (`state` is `sent`, `saved` or `failed`, with `bug_uid` and `code`) and `bug_form_closed` to the script that opened it. `close_bug_form` closes it.
- `texts` and `colors` in the message replace the texts and colors at the top of `bug_form.gui_script`. The font has the letters of English only. For other languages set a font of your own with `go.set("#form", "fonts", font, { key = "form" })`, of size 32.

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

`tools/test_form.py` uses the form in a real engine on a virtual screen, with a local server in place of the service. The checks on GitHub show how to set it up.

The package script uses tracked files. It includes the example for people opening the ZIP directly. Defold imports only `blazium_games/` when a project uses the ZIP as a library. The consumer test serves the ZIP on loopback, fetches it in a clean project and builds with Defold's cloud service. The Linux smoke test launches the headless game and verifies the Lua bindings without sending a report.

## Releases

CI builds the ZIP once, checks its SHA-256 digest and uses that same artifact for Linux, Windows, macOS, iOS, Android and both WebAssembly targets. Only the Linux test launches the game. The mobile builds check compilation and linking without signing or store submission.

To release, update `project.version` in `game.project` and land the change on `main`. Push a matching version tag such as `v1.1.0` on that commit. Once all checks pass, the release job publishes the tested ZIP and checksum to GitHub Releases.
