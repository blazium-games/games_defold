# games_defold

Native Defold engine library for Blazium Games. It is compiled into [blazium-games/defold](https://github.com/blazium-games/defold) on the `blazium` branch. It is not a game native extension: there is no `ext.manifest`, and Bob is not the build.

Lua entry points are `blazium.games`, `blazium.lobby`, `blazium.ice`, `blazium.sapi`, `blazium.service`, and `blazium.set_listener`.

Desktop builds load `blazium_api64.dll` or `libblazium_api.so` when it is next to the engine. HTML5 builds call `window.Blazium` and `POST /blazium/token` for the `sapi` and `lobby` audiences only.

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The engine compile that produces `dmengine` lives on the fork and needs `DM_PACKAGES_URL`. See `docs/HANDOFF.md`.
