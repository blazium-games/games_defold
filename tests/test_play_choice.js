// Exercise the Emscripten library with a fake page. No request leaves the test.
const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const test = require("node:test");
const vm = require("node:vm");

const source = readFileSync("blazium_games/lib/web/library_blazium_games.js", "utf8")
    .replace('{{{ makeDynCall("vii", "callback") }}}', "callback");

function load(origin, host) {
    const library = {};
    const requests = [];
    const context = {
        LibraryManager: { library },
        mergeInto: Object.assign,
        window: { location: { origin }, Blazium: host },
        lengthBytesUTF8: value => Buffer.byteLength(value),
        stringToUTF8: (value, output) => { output.text = value; },
        UTF8ToString: value => value,
        _malloc: () => ({}),
        XMLHttpRequest: class {
            open(method, url) { requests.push({ method, url }); }
            setRequestHeader() {}
            send(body) { this.responseText = '{"ok":true}'; }
        },
    };
    vm.runInNewContext(source, context);
    context.BlaziumConsentState = library.$BlaziumConsentState;
    context.BlaziumConsent = library.$BlaziumConsent;
    context.BlaziumGamesCalls = library.$BlaziumGamesCalls;
    return { library, requests };
}

function browser(answer = {}) {
    const calls = [];
    const host = {
        godotCall: (method, json, receive) => {
            const data = JSON.parse(json);
            calls.push({ method, data });
            queueMicrotask(() => {
                const result = method === "analytics.getState" ?
                    { sessions_available: true, storage_available: true, ...answer } :
                    { consent: data.usage ? "granted" : "denied", sessions_agreed: data.usage === true };
                receive(JSON.stringify({ ok: true, data: result }));
            });
        }
    };
    const { library, requests } = load("https://game.play.blazium.online", host);
    const call = (method, data = {}) => JSON.parse(library.BlaziumGames_Call(method, JSON.stringify(data)).text);
    const form = command => call("defoldConsent." + command);
    const tick = async () => { await new Promise(resolve => setImmediate(resolve)); return form("poll"); };
    const start = (method, data = {}) => library.BlaziumGames_Start(method, JSON.stringify(data));
    return { call, start, form, tick, calls, requests, host };
}

test("only the v2 form may forward a browser session choice and scene", async () => {
    const page = browser({ consent: "granted" });
    page.call("analytics.setConsent", { analytics: true, consent_text: 2 });
    page.form("acceptV2");
    page.start("analytics.screen", { screen: "Start" });
    assert.equal(page.form("openV2").pending, true);
    const first = await page.tick();
    assert.equal(first.show, true);
    assert.equal(first.analytics, false);
    assert.deepEqual(page.calls.map(c => c.method), ["analytics.setConsent", "analytics.screen", "analytics.getState"]);
    assert.equal(page.form("acceptV2").pending, true);
    page.form("acceptV2");
    const saved = await page.tick();
    assert.equal(saved.answered, true);
    assert.equal(saved.analytics, true);
    page.form("cancel");
    page.call("analytics.screen", { name: "World", fields: { unneeded: 23 } });
    assert.deepEqual(page.calls.slice(3, 5), [
        { method: "analytics.setConsentFromWindow", data: { usage: true, text_version: 2, scene: "Start" } },
        { method: "analytics.setScene", data: { scene: "World" } }
    ]);
    assert.equal(page.calls[5].method, "analytics.screen");
    assert.deepEqual(page.requests, []);
});

test("older hosts, unavailable storage and restricted pages stay closed", async () => {
    for (const answer of [{storage_available: false}, ...[false, "true", 1, null, undefined].map(
        sessions_available => ({ sessions_available }))]) {
        const page = browser(answer);
        page.form("settingsV2");
        assert.equal((await page.tick()).show, false);
        page.form("acceptV2");
        assert.deepEqual(page.calls.map(c => c.method), ["analytics.getState"]);
    }
});

test("decline is explicit, cancellation and late replies never give consent", async () => {
    const page = browser({ consent: "denied" });
    page.form("openV2");
    assert.equal((await page.tick()).show, false);
    page.form("settingsV2");
    assert.equal((await page.tick()).show, true);
    page.form("decline");
    const saved = await page.tick();
    assert.equal(saved.answered, true);
    assert.equal(saved.analytics, false);
    assert.deepEqual(page.calls[2].data, { usage: false, text_version: 2, scene: "" });
    page.call("analytics.screen", { screen: "Ending" });
    assert.equal(page.calls.some(c => c.method === "analytics.setScene"), false);
    const previous = browser({ consent: "granted", consent_text: 2 });
    previous.form("openV2");
    previous.form("cancel");
    await previous.tick();
    assert.deepEqual(previous.calls.map(c => c.method), ["analytics.getState"]);
});

test("only a current agreed session is selected, never saved analytics", async () => {
    for (const sessions_agreed of [true, false, "true", null]) {
        const page = browser({ consent: "granted", consent_text: 2, sessions_agreed });
        page.form("openV2");
        const state = await page.tick();
        assert.equal(state.analytics, sessions_agreed === true);
        assert.equal(state.answered, false);
        assert.equal(state.show, sessions_agreed !== true);
        assert.equal(page.calls.length, 1);
    }
});
