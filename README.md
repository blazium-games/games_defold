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
    require_consent = true,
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
- After `set_consent(true)`, a random 32-character hex `install_id` is saved in `analytics_state.json` and reused across restarts so multiple launches of the game count as one player. Calling `set_consent(false)` or `delete_my_data()` empties the queue and deletes the saved `install_id`.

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
