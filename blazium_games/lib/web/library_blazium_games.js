// HTML5 bridge for the Blazium Games native extension. The play origin loads /blazium-sdk.js.
// This file only talks to window.Blazium and POST /blazium/token.

var LibraryBlaziumGames = {
    $BlaziumGamesCalls: {next: 1, done: {}},

    BlaziumGames_PageOrigin: function (buffer, capacity) {
        var origin = typeof window !== "undefined" && window.location ? window.location.origin : "";
        stringToUTF8(origin && lengthBytesUTF8(origin) < capacity ? origin : "", buffer, capacity);
    },

    BlaziumGames_HasHost: function () {
        var host = (typeof window !== "undefined") ? window.Blazium : null;
        return (host && typeof host.godotCall === "function") ? 1 : 0;
    },

    BlaziumGames_Call: function (methodPtr, paramsPtr) {
        var host = (typeof window !== "undefined") ? window.Blazium : null;
        var method = UTF8ToString(methodPtr);
        var params = UTF8ToString(paramsPtr);
        var text = "";
        if (!host || typeof host.godotCall !== "function") {
            text = "{\"ok\":false,\"error\":{\"code\":\"NO_HOST\",\"message\":\"window.Blazium is not available\",\"retryable\":false}}";
        } else {
            host.godotCall(method, params, function (json) { text = json || ""; });
            if (!text) {
                text = "{\"ok\":false,\"error\":{\"code\":\"TIMEOUT\",\"message\":\"the host did not answer\",\"retryable\":true}}";
            }
        }
        var size = lengthBytesUTF8(text) + 1;
        var out = _malloc(size);
        stringToUTF8(text, out, size);
        return out;
    },

    // The page answers after a network call. Start one, then ask for its answer each frame.
    BlaziumGames_Start__deps: ["$BlaziumGamesCalls"],
    BlaziumGames_Start: function (methodPtr, paramsPtr) {
        var host = (typeof window !== "undefined") ? window.Blazium : null;
        if (!host || typeof host.godotCall !== "function") {
            return 0;
        }
        var id = BlaziumGamesCalls.next++;
        host.godotCall(UTF8ToString(methodPtr), UTF8ToString(paramsPtr), function (json) {
            BlaziumGamesCalls.done[id] = json || "{\"ok\":false,\"error\":{\"code\":\"SERVER_ERROR\",\"message\":\"the page gave no answer\",\"retryable\":true}}";
        });
        return id;
    },

    // A bug report names the running play session only when the player agreed to usage events. The page knows
    // both. Without its answer the report goes out without the session.
    BlaziumGames_StartReport__deps: ["$BlaziumGamesCalls"],
    BlaziumGames_StartReport: function (paramsPtr) {
        var host = (typeof window !== "undefined") ? window.Blazium : null;
        if (!host || typeof host.godotCall !== "function") {
            return 0;
        }
        var params = UTF8ToString(paramsPtr);
        var id = BlaziumGamesCalls.next++;
        var sent = false;
        var send = function (json) {
            if (sent) {
                return;
            }
            sent = true;
            try {
                var state = JSON.parse(json).data;
                if (state.consent === "granted" && state.session_active === true && /^[0-9a-f]{32}$/.test(state.session_id)) {
                    var report = JSON.parse(params);
                    report.session_id = state.session_id;
                    params = JSON.stringify(report);
                }
            } catch (err) {
                // An older page: no session.
            }
            host.godotCall("bugs.report", params, function (answer) {
                BlaziumGamesCalls.done[id] = answer || "{\"ok\":false,\"error\":{\"code\":\"SERVER_ERROR\",\"message\":\"the page gave no answer\",\"retryable\":true}}";
            });
        };
        setTimeout(send, 2000);
        host.godotCall("analytics.getState", "{}", send);
        return id;
    },

    BlaziumGames_Result__deps: ["$BlaziumGamesCalls"],
    BlaziumGames_Result: function (id) {
        var text = BlaziumGamesCalls.done[id];
        if (text === undefined) {
            return 0;
        }
        delete BlaziumGamesCalls.done[id];
        var size = lengthBytesUTF8(text) + 1;
        var out = _malloc(size);
        stringToUTF8(text, out, size);
        return out;
    },

    BlaziumGames_Token: function (urlPtr, audiencePtr) {
        var url = UTF8ToString(urlPtr);
        var audience = UTF8ToString(audiencePtr);
        var origin = typeof window !== "undefined" && window.location ? window.location.origin : "";
        var text = "";
        if (!origin || (url !== origin + "/blazium/token" && url !== origin + "/.proxy/blazium/token")) {
            return 0;
        }
        try {
            var xhr = new XMLHttpRequest();
            xhr.open("POST", url, false);
            xhr.setRequestHeader("Content-Type", "application/json");
            xhr.send(JSON.stringify({audience: audience}));
            text = xhr.responseText || "";
        } catch (err) {
            text = "{\"ok\":false,\"error\":{\"code\":\"NETWORK\",\"message\":\"the token request failed\",\"retryable\":true}}";
        }
        if (text.indexOf("/blazium/token") !== -1 && text.indexOf("\"ok\"") === -1) {
            text = "{\"ok\":false,\"error\":{\"code\":\"NETWORK\",\"message\":\"the token request failed\",\"retryable\":true}}";
        }
        var size = lengthBytesUTF8(text) + 1;
        var out = _malloc(size);
        stringToUTF8(text, out, size);
        return out;
    },

    BlaziumGames_Listen: function (callback) {
        var host = (typeof window !== "undefined") ? window.Blazium : null;
        if (!host || typeof host.godotOnEvent !== "function" || !callback) {
            return;
        }
        host.godotOnEvent(function (name, json) {
            var namePtr = stringToNewUTF8(name || "");
            var jsonPtr = stringToNewUTF8(json || "{}");
            {{{ makeDynCall("vii", "callback") }}}(namePtr, jsonPtr);
            _free(namePtr);
            _free(jsonPtr);
        });
    }
};

mergeInto(LibraryManager.library, LibraryBlaziumGames);
