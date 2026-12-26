# games_defold

Native Defold engine library for Blazium Games. It is compiled into [blazium-games/defold](https://github.com/blazium-games/defold) on the `blazium` branch. It is not a game native extension: there is no `ext.manifest`, and Bob is not the build.

Lua entry points are `blazium.games`, `blazium.lobby`, `blazium.ice`, `blazium.sapi`, `blazium.service`, and `blazium.set_listener`.

Desktop builds load `blazium_api64.dll` or `libblazium_api.so` when it is next to the engine. HTML5 builds call `window.Blazium` and `POST /blazium/token` for the `sapi` and `lobby` audiences only.

## Analytics, persistent queue and Lua tables

All `blazium.games` calls accept native Lua tables (and keep raw JSON strings working for backward compatibility).

```lua
blazium.games.configure_analytics({
    app_id = "GAME_UID",
    build_id = "BUILD_UID",
    app_version = "1.0.0",
})

-- Save a persistent random install id on disk only after consent.
blazium.games.set_consent(true)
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

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The engine compile that produces `dmengine` lives on the fork and needs `DM_PACKAGES_URL`.
