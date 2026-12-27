// Exercise the Emscripten library with a fake page. No request leaves the test.
require("./test_play_choice.js");
const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const test = require("node:test");
const vm = require("node:vm");

const source = readFileSync("blazium_games/lib/web/library_blazium_games.js", "utf8")
    .replace('{{{ makeDynCall("vii", "callback") }}}', "callback");

function load(origin) {
    const library = {};
    const requests = [];
    vm.runInNewContext(source, {
        LibraryManager: { library },
        mergeInto: Object.assign,
        window: { location: { origin } },
        lengthBytesUTF8: value => Buffer.byteLength(value),
        stringToUTF8: (value, output) => { output.text = value; },
        UTF8ToString: value => value,
        _malloc: () => ({}),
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
