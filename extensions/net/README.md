# net

An extension that lets the scripts of a game ask servers over HTTPS, for example for a list of high scores. The game never waits: threads do the work, and the answer comes in a later tick.

```lua
function start()
    top = net.request("https://scores.example.com/top?count=10")
end

function on_net_answer(answer)
    if answer.request ~= top then return end
    if answer.status == 200 then log(answer.text) else log("no scores", answer.status, answer.error) end
end
```

## Put it into a game

Build it with one command in this folder, where `include` is the folder with `kiln/extension.h`:

| System | Command |
|---|---|
| Windows, in the x64 Native Tools Command Prompt for VS | `cl /LD /MT /O2 /EHsc /std:c++20 /DNOMINMAX /I..\..\include net.cpp fetch_windows.cpp /Fe:net.dll winhttp.lib` |
| Linux | `c++ -shared -fPIC -O2 -std=c++20 -fvisibility=hidden -static-libstdc++ -static-libgcc -I../../include net.cpp fetch_curl.cpp -o net.so` |
| macOS | `c++ -shared -O2 -std=c++20 -fvisibility=hidden -I../../include net.cpp fetch_curl.cpp -o net.dylib` |

Copy the library and `net.extension.json` into `extensions/net` of the game, and list it in `project.json`, with the servers that the game may talk to:

```json
"extensions": {"extensions/net/net.extension.json": {"hosts": "scores.example.com localhost"}}
```

A game for several systems needs the library of each. `kiln export` packs the right one.

## Ask something

`net.request(url, options)` returns the number of the request at once. All options can be left out:

| Option | What it is |
|---|---|
| `method` | `GET`, `POST`, `PUT`, `PATCH`, or `DELETE`. `GET` if it is missing |
| `body` | A text to send, not with `GET` |
| `headers` | A table, such as `{["Content-Type"] = "application/json"}` |
| `seconds` | How long to wait for the whole answer: 10 if it is missing, and at most 120 |

Every script with a function `on_net_answer` gets all answers, so compare `request`:

| Field | What it is |
|---|---|
| `request` | The number that `net.request` returned |
| `status` | The status of HTTP, such as 200 or 404, and 0 if there was no answer |
| `text` | What the server sent, if there was an answer |
| `error` | Why there was none |

* **Everybody is offline at times.** A game must also work without an answer
* 4 requests run at the same time, and 64 more can wait. An answer can have 16 MB
* A request goes on when the scene changes. It ends with the game, also if nothing was sent yet
* It does not follow redirects. Their status is 301 to 308
* Answers come in real time, also when the game runs faster, as in `kiln test`. So test a script by calling `on_net_answer` yourself: `world.find("scores"):call("on_net_answer", {request = 1, status = 200, text = "..."})`

## What it does not allow

* Servers that are not in `hosts`
* `http`, except for `localhost` and `127.0.0.1`, which are for trying a server on your own computer
* Servers whose certificate the system does not trust

It sends no cookies, and never signs in with the name of the player. Whoever has the game can read its files, so do not put a password or a secret key into it, and let the server check what it gets.

## How it works

`net.cpp` is the same everywhere. `fetch_windows.cpp` uses WinHTTP, which is part of Windows, and `fetch_curl.cpp` the libcurl of the system, on Linux and macOS. Without libcurl, the game still runs, and the answers say that it is missing. `tests/extension_net_test.cpp` tests it with a small server.
