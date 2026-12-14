# Pocket DMX protocol

The node serves one web page and talks to it over a WebSocket at `/ws`. All
WebSocket messages are JSON text frames with a `type` field. A few actions use
plain HTTP endpoints under `/api/`.

The page in `main/web/index.html` contains a demo mode (`simulate()`) that
mirrors the behaviour described here.

## Colour sequences

Every spot has a colour sequence: 1 to 8 colours, a time per colour and a fade
share. With one colour the spot simply shows it. With more, the node plays them
in a loop while `play` is on: each colour lasts `t` ms; during the first `f` %
of that time it fades in from the colour before, then it holds. `f` = 0 is a
hard change, 100 a fade all the time. The node renders the sequences itself
(every 20 ms), so they run without a phone and continue after a restart.

```json
{"c":["ff000000","00ff0000","0000ff00"],"t":400,"f":0}
```

| Field | Meaning                                                     |
|-------|-------------------------------------------------------------|
| `c`   | 1-8 colours as text `"rrggbbww"` (hex, red, green, blue, white) |
| `t`   | time per colour in ms, 200-60000 (rounded and clamped)       |
| `f`   | fade share in %, 0-100                                        |

Each spot also has a *selected colour* (`cur`): the one that is being edited
and that the spot shows while stopped. `rgbw` messages change the selected
colour. Changing `t` while a sequence runs keeps the progress of the running
colour (e.g. half faded in) and goes on at the new speed; `play` from stopped
and loading a scene start all sequences together.

## Server -> client

### `state` (light state)

Sent to a client right after it connects, and to all clients after every
change (coalesced, at most 20 per second).

```json
{"type":"state","master":230,"blackout":false,"strobe":0,
 "spots":[[255,96,0,0],[255,0,60,40],[0,90,255,0],[255,140,40,120]],
 "dims":[255,255,200,255],
 "seq":[{"c":["ff600000"],"t":2000,"f":50},{"c":["ff003c28","ffa00000"],"t":400,"f":0},…],
 "cur":[0,1,0,0],"play":true,"pos":[0,215,0,0],
 "dmx":[230,255,96,0,0,255,0,60,40,0,71,200,0,255,140,40,120,0]}
```

| Field      | Meaning                                                              |
|------------|----------------------------------------------------------------------|
| `master`   | 0-255, lamp channel 1 (overall dimmer)                               |
| `blackout` | `true` = all 18 channels are sent as 0, the rest of the state is kept |
| `strobe`   | 0-255, lamp channel 18 (0 = off). Always 0 after power-up            |
| `spots`    | 4 × `[R,G,B,W]`, 0-255 each: the selected colour of each spot      |
| `dims`     | 4 × 0-255: brightness per spot, applied by the node                  |
| `seq`      | 4 colour sequences, see above                                         |
| `cur`      | 4 × index of the selected colour                                      |
| `play`     | sequences run                                                         |
| `pos`      | 4 × ms: position of each sequence in its cycle, for the page's preview |
| `dmx`      | the 18 values the node has put into its DMX send buffer, starting at the start address; while a sequence runs this is the moment of sending |

Channel values: ch1 = `master`, ch2-17 = `round(colour × dim / 255)`,
ch18 = `strobe`; all 0 during blackout.

### `state` (scene list)

Sent to a client right after it connects, and to all clients after every scene
operation. The page merges it into its state, like the light state above.

```json
{"type":"state","scenes":[{"name":"Warm","master":200,"dims":[255,255,255,255],"seq":[{"c":["ff6e0adc"],"t":2000,"f":50},…]}]}
```

A scene stores the sequences of the four spots (scenes saved by the first
firmware appear with one colour per spot). The list is built scene by scene;
with 16 scenes of 8 colours per spot it is about 10 KB.

Scenes are listed in their stored order: new scenes are appended, `move` changes the
order. The order survives a restart.

### `info`

Sent right after connecting, every 5 s, immediately after a `config`
message, and immediately when the WLAN status changes (connected, lost, own
WLAN on or off, failed attempt), so the page can follow "Verbinden".

```json
{"type":"info","info":{"version":"0.1.0-6937e7a","build":"b92a0248","ip":"192.168.178.57","rssi":-58,
 "temp":43.5,"uptime":3720,"fps":100.0,"ssid":"Heimnetz","addr":1,
 "mode":"sta","frame":"short","interval":10,
 "white":[[218,255,169],[255,255,255],[255,255,255],[255,255,255]],"white_level":[198,255,255,255]}}
```

| Field      | Meaning                                                                 |
|------------|-------------------------------------------------------------------------|
| `version`  | firmware version: `0.1.0-<git state>` (`-dirty` with uncommitted changes) |
| `build`    | start of the firmware's SHA-256; changes with every build (the page uses it to see whether an update started) |
| `trial`    | `true` while a firmware from an update is not yet confirmed; omitted otherwise |
| `ip`       | address in the home network, or `192.168.4.1` without one               |
| `rssi`     | home network signal in dBm, `null` when not connected                   |
| `temp`     | chip temperature in °C; omitted if the sensor is unavailable           |
| `uptime`   | seconds since start                                                     |
| `fps`      | measured DMX frames per second                                          |
| `ssid`     | configured home network, `""` if none                                   |
| `addr`     | DMX start address (1-495)                                               |
| `white`    | white balance per spot: four mixes `[R,G,B]` at full scale, see `config` |
| `white_level` | per spot, the brightness the mix was compared at (no effect on the light) |
| `net_err`  | only while not in the home network: why the last attempt failed – `auth` (wrong password, mostly), `notfound`, `other` |
| `pos`      | position of each sequence in ms (every 5 s, keeps the preview in step)  |
| `heap`, `heap_min` | free memory now and the lowest seen since start, in bytes        |
| `mode`     | `sta` = home network only, `ap` = own WLAN only (no home network configured), `apsta` = home network configured but not reachable, own WLAN on as well |
| `frame`    | `short` = only as many slots as needed, `full` = always 512 slots       |
| `interval` | time between two DMX frames in ms                                       |

### `error`

Sent only to the client whose message was rejected.

```json
{"type":"error","code":"scenes_full","msg":"At most 16 scenes. Delete one first."}
```

`code` is a fixed id; the page shows its own text for it in the user's language
(German or English). `msg` is English, for logs and as fallback for a code the
page does not know.

| `code`         | meaning                                                          |
|----------------|------------------------------------------------------------------|
| `scenes_full`  | a new scene, but 16 are stored already                           |
| `scene_gone`   | the scene named in the message does not exist                    |
| `name_taken`   | rename to a name another scene already has                       |
| `store_scene`  | the scene changed, but could not be written to flash             |
| `store_config` | the setting changed, but could not be written to flash           |
| `invalid`      | the message itself is wrong (unreadable, unknown type, value out of range); `msg` says what (mostly the field) |

## Client -> server

### `set`

Any combination of the fields below. `spot` is required with `rgbw`, `dim`,
`seq` or `cur` and is `0`-`3` or `"all"`.

```json
{"type":"set","master":200}
{"type":"set","blackout":true}
{"type":"set","strobe":0}
{"type":"set","spot":2,"rgbw":[255,0,0,0]}
{"type":"set","spot":"all","dim":128}
{"type":"set","spot":1,"seq":{"c":["ff000000","0000ff00"],"t":1500,"f":50},"cur":1}
{"type":"set","spot":1,"cur":0}
{"type":"set","play":false}
```

- `seq` replaces the whole sequence of the spot (the page sends it on every
  change of colours, order, time or fade). `rgbw` and `seq` in one message is
  an error.
- `cur` selects a colour; it is clamped to the sequence.
- `play` starts or stops all sequences.

Numbers are rounded and clamped to 0-255. Wrong types are rejected with an
`error`.

### `scene`

```json
{"type":"scene","op":"save","name":"Party"}
{"type":"scene","op":"load","name":"Party"}
{"type":"scene","op":"delete","name":"Party"}
{"type":"scene","op":"move","name":"Party","to":0}
{"type":"scene","op":"rename","name":"Party","new":"Feier"}
{"type":"scene","op":"save","name":"Party","master":200,"seq":[{…},{…},{…},{…}],"dims":[255,255,255,255],"to":2}
```

- `save` stores `master`, the sequences and `dims` (not blackout, not strobe,
  not `play`). An existing scene with the same name is overwritten and keeps
  its position.
- `save` with `master`, `seq` and `dims` stores these values instead of the
  current light (the page uses it to undo an overwrite or a delete). All three
  must be present, or none. The older form with `spots` (4 colours) instead of
  `seq` is still accepted; both together are an error. With `to`, the scene is
  also moved to that position.
- `move` puts the scene at list position `to` (0-based, clamped to the end of
  the list). An unknown name is an error. `to` with `load` or `delete` is an
  error, too.
- `rename` gives the scene a new name; content and position stay. An unknown
  name or a new name that another scene already has is an error.
- `load` restores those values, selects the first colour of every spot, starts
  playing and ends a blackout. Strobe is left as it is.
- The scene list is sent to all clients after every scene message that could be
  parsed, also after an error, and also after a scene message that is rejected
  before that (invalid name, invalid values). So every scene message is answered
  with exactly one scene list.
- Client messages may be up to 2048 bytes (the largest is the undo of a scene
  with 8 colours per spot and a long name).
- At most 16 scenes. Names: 1-24 characters, at most 96 bytes of UTF-8, no
  control characters, not only spaces. Invalid names are rejected, never
  shortened.

### `config`

Any combination of:

```json
{"type":"config","addr":1,"frame":"short","interval":10}
{"type":"config","spot":0,"white":[218,255,169],"white_level":198}
```

- `addr`: 1-495, rounded and clamped.
- `frame`: `"short"` or `"full"`.
- `interval`: ms between frames, clamped to 1000 at most and at least the
  length of one frame plus 1 ms (short frame at address 1: 3 ms; 512 slots:
  24 ms).
- `white`: white balance, three values 0-255: the mix of red, green and blue
  that has the tint of the spot's white LEDs. The node scales it so its largest
  value is 255 and corrects the white part of every colour of that spot with it:
  `m = min(r,g,b)`, out = `(c - m) + round(m * white / 255)`. Pure colours stay,
  white is fully corrected, pale colours in between. The white LED channel is
  not touched. Default `[255,255,255]` (no correction).
- `white_level`: 0-255, the brightness the mix was compared at. Only stored for
  adjusting later; no effect on the light. Without it, the largest value of
  `white` is taken (older pages).
- `spot`: 0-3, the spot `white` and `white_level` belong to; without it, all spots.

The answer is an `info` message to all clients.

### `cal`

White balance comparison on the lamp, shown instead of the light (the light
itself and its sequences stay as they are, nothing is stored):

```json
{"type":"cal","spot":2,"show":[169,198,131]}
{"type":"cal","show":null}
```

While shown: master full, `spot` (0-3, default 0) gives the mix `show` without correction, the
other three spots their white LEDs only, no strobe. It ends with `"show":null`
or by itself 15 s after the last `cal` message; the page repeats it every 5 s.

## HTTP

| Method | Path              | Body / answer                                                            |
|--------|-------------------|--------------------------------------------------------------------------|
| GET    | `/`               | the page, gzip-compressed                                                |
| GET    | `/api/wifi/scan`  | runs a new scan (about 2 s), answers `[{"ssid":"…","rssi":-52}, …]`, strongest first. `?cached=1` answers the last result at once |
| POST   | `/api/wifi`       | `{"ssid":"…","pass":"…"}`; stores the home network and connects to it after answering `{"ok":true}`. Refused: 400 with `{"ok":false,"code":…,"msg":…}`, `code` one of `bad_ssid`, `bad_pass`, `pass_length` (not 8 to 63 characters or 64 hex digits); 500 with `store_wifi` |
| POST   | `/api/selftest`   | runs the DMX self-test, answers its result (below)                       |
| POST   | `/api/reboot`     | answers `{"ok":true}`, then restarts                                     |
| POST   | `/api/ota`        | firmware update (below)                                                   |

Every POST except `/api/ota` must be sent as `Content-Type: application/json`;
otherwise the node answers 415 with `{"ok":false}` (no `code`). Every request must name the node
in `Host`: `pocket-dmx`, `pocket-dmx.local`, `pocket-dmx.` plus a local router suffix (`lan`,
`home`, `home.arpa`, `localdomain`, `internal`, `fritz.box`, `speedport.ip`), or one of the
node's addresses; anything else is refused with 403 (protection against DNS rebinding).

### Firmware update

`POST /api/ota` with the `.bin` file as body, `Content-Type: application/octet-stream` and
`Content-Length`. There is no password: anyone who reaches the page may update (owner's decision).
A foreign web page cannot: the content type needs a CORS preflight the node never grants, and
`Host` and `Origin` must be the node.

The node checks the start of the file before writing (ESP image, chip ESP32-S3, project
`esp32-pocket-dmx`), writes it to the other firmware slot, checks the whole image at the end and
only then switches. Answers:

| Status | `code`        | meaning                                                              |
|--------|---------------|----------------------------------------------------------------------|
| 200    | –             | `{"ok":true}`; the node stores pending settings and restarts about 0.5 s later |
| 400    | `bad_image`   | not a firmware of this project; nothing was written                  |
| 400    | `damaged`     | the image failed its checksum; the old firmware keeps running        |
| 409    | `ota_busy`    | an update just finished (restart pending), or the running firmware is still on trial |
| 411    | `bad_image`   | no body                                                              |
| 413    | `too_big`     | larger than the firmware slot; the node closes at once, the answer may be lost |
| 415    | –             | wrong content type                                                   |
| 500    | `ota_failed`  | writing failed; the old firmware keeps running                       |

Refusals other than 413 read the rest of the upload first, so the answer reaches the browser.

A new firmware starts on trial. It confirms itself after 30 s once a phone has the page open,
or after 60 s with a WLAN up. Any restart before that (crash, power loss, "Neu starten") brings
the previous firmware back. A firmware flashed over USB needs no confirmation.

Self-test result:

```json
{"ok":true,"frames":5,"mismatches":0,"break_us":178,"mab_us":17,
 "interval_us":10002,"min_gap_us":9880,"slots":18,"min_gap_limit_us":1204,
 "result":"ok","msg":"DMX signal OK: …"}
```

`result` says which text the page shows; it builds the sentence from the numbers
in its own language. The node decides in this order:

1. `not_run`: the test could not run; `msg` carries the error name in brackets.
2. `no_signal`: no BREAK measured.
3. `gap`: the data is correct, but two frames came closer than `min_gap_limit_us`
   (shortest gap: `min_gap_us`).
4. `ok` or `bad`: timing and data correct, or not.

Without a self-test on the node the answer is
`{"ok":false,"result":"not_run","code":"selftest_unavailable","msg":"…"}`.
`msg` is English, for logs and older pages.

The self-test reads the node's own DMX output back at the chip pin. It proves
timing and data leave the chip correctly; it cannot see the RS485 driver chip,
the cable or the lamp.

## Captive portal

The node's own WLAN `Pocket-DMX` (WPA2, password `12345678`) is on
without a stored home network, about 15 s after power-up when the home network
is not found, and 60 s after the home network was lost. While it is on, the
node keeps looking for the home network every 30 s. With a phone in the own
WLAN it first scans only the known channel (the own WLAN uses the same one, so
the phone notices nothing) and tries to connect only when the network is
there; across all channels it searches only when no phone is connected, or at
most every 5 minutes (counted again from each phone joining).

While the own WLAN is on, the node answers every DNS
query with `192.168.4.1`. Unknown paths are redirected (302) to
`http://192.168.4.1/` when the `Host` header names some other server, so phones
open the page on their own. Requests for the node itself get a 404.
