// Exercise the Emscripten library with a fake page. No request leaves the test.
require("./test_play_choice.js");
const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const test = require("node:test");
const vm = require("node:vm");

const source = readFileSync("blazium_games/lib/web/library_blazium_games.js", "utf8")
    .replace('{{{ makeDynCall("vii", "callback") }}}', "callback");

function load(origin, page) {
    const library = {};
    const requests = [];
    vm.runInNewContext(source, {
        LibraryManager: { library },
        BlaziumGamesCalls: { next: 1, done: {} },
        mergeInto: Object.assign,
        window: { location: { origin }, Blazium: page },
        setTimeout: (run) => { if (page) { page.late = run; } },
        lengthBytesUTF8: value => Buffer.byteLength(value),
        stringToUTF8: (value, output) => { output.text = value; },
        UTF8ToString: value => value,
        _malloc: () => ({}),
        stringToNewUTF8: value => value,
        _free() {},
        XMLHttpRequest: class {
            open(method, url) { requests.push({ method, url }); }
            setRequestHeader() {}
            send(body) { this.responseText = '{"ok":true}'; }
        },
    });
    return { library, requests };
}

test("the Web runtime reads the exact origin or clears it if it cannot fit", () => {
    const origin = "https://game.play.blazium.online";
    const { library } = load(origin);
    const buffer = {};
    library.BlaziumGames_PageOrigin(buffer, 256);
    assert.equal(buffer.text, origin);
    library.BlaziumGames_PageOrigin(buffer, origin.length);
    assert.equal(buffer.text, "");
});

test("the browser bridge refuses a different origin or path before opening a request", () => {
    const origin = "https://game.play.blazium.online";
    const { library, requests } = load(origin);
    for (const url of ["https://other.play.blazium.online/blazium/token", origin + "/wrong"]) {
        assert.equal(library.BlaziumGames_Token(url, "sapi"), 0);
    }
    assert.deepEqual(requests, []);
    const url = origin + "/blazium/token";
    assert.equal(library.BlaziumGames_Token(url, "sapi").text, '{"ok":true}');
    assert.deepEqual(requests, [{ method: "POST", url }]);
});

// A page that answers analytics.getState with `state`. Null means that it does not answer.
function report(state) {
    const page = {
        reports: [],
        godotCall(method, params, done) {
            if (method === "analytics.getState") {
                if (state !== null) {
                    done(state);
                }
                return;
            }
            assert.equal(method, "bugs.report");
            page.reports.push(JSON.parse(params));
            done('{"ok":true,"data":{"bug_uid":"bug_1"}}');
        },
    };
    const { library } = load("https://game.play.blazium.online", page);
    page.library = library;
    page.id = library.BlaziumGames_StartReport('{"message":"stuck \\"here\\"","report_id":"0123456789abcdef"}');
    return page;
}

test("a bug report names the play session only after a yes to usage events", () => {
    const session_id = "0123456789abcdef0123456789abcdef";
    const answer = (data) => JSON.stringify({ ok: true, data });
    const plain = { message: 'stuck "here"', report_id: "0123456789abcdef" };
    const agreed = report(answer({ consent: "granted", session_active: true, session_id }));
    assert.deepEqual(agreed.reports, [{ ...plain, session_id }]);
    assert.equal(agreed.library.BlaziumGames_Result(agreed.id).text, '{"ok":true,"data":{"bug_uid":"bug_1"}}');
    for (const state of [
        answer({ consent: "unknown", session_active: true, session_id }),
        answer({ consent: "denied", session_active: true, session_id }),
        answer({ consent: "granted", session_active: false, session_id }),
        answer({ consent: "granted", session_active: true, session_id: "player@example.com" }),
        '{"ok":false,"error":{"code":"BAD_REQUEST"}}',
        "",
    ]) {
        assert.deepEqual(report(state).reports, [plain], state);
    }
});

test("a page that does not know its session still gets the bug report, once", () => {
    const page = report(null);
    assert.equal(page.reports.length, 0);
    page.late();
    page.late();
    assert.equal(page.reports.length, 1);
    assert.equal(load("https://game.play.blazium.online").library.BlaziumGames_StartReport("{}"), 0);
});

test("each call of the page keeps its own answer until the game takes it or drops it", () => {
    const waiting = [];
    const { library } = load("https://game.play.blazium.online", {
        godotCall(method, params, done) { waiting.push({ method, params, done }); },
    });
    const first = library.BlaziumGames_Start("player.ownership", "{}");
    const second = library.BlaziumGames_Start("lobby.send", '{"action_id":"move"}');
    assert.equal(library.BlaziumGames_Result(first), 0);
    waiting[1].done('{"ok":true,"data":{"request_id":"2"}}');
    assert.equal(library.BlaziumGames_Result(first), 0);
    assert.equal(library.BlaziumGames_Result(second).text, '{"ok":true,"data":{"request_id":"2"}}');
    assert.equal(library.BlaziumGames_Result(second), 0);
    library.BlaziumGames_Drop(first);
    waiting[0].done('{"ok":true}');
    assert.equal(library.BlaziumGames_Result(first), 0);
    assert.equal(load("https://game.play.blazium.online").library.BlaziumGames_Start("time.now", "{}"), 0);
});

test("a refused chat reaches the listener alongside the raw reply", () => {
    const events = [];
    const page = { godotOnEvent(fn) { this.emit = fn; } };
    const { library } = load("https://game.play.blazium.online", page);
    library.BlaziumGames_Listen((name, json) => events.push([name, JSON.parse(json)]));
    const raw = { id: "3", ok: false, err: { code: "CHAT_REJECTED", msg: "No chat" } };
    const detail = { request_id: "3", code: raw.err.code, message: raw.err.msg };
    page.emit("lobby.message", JSON.stringify(raw));
    page.emit("lobby.chat_rejected", JSON.stringify(detail));
    assert.deepEqual(events, [["lobby.message", raw], ["lobby.chat_rejected", detail]]);
});
