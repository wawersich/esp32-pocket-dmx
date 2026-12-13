# Pocket DMX protocol

The node serves one web page and talks to it over a WebSocket at `/ws`. All
WebSocket messages are JSON text frames with a `type` field. A few actions use
plain HTTP endpoints under `/api/`.

The page in `main/web/index.html` contains a demo mode (`simulate()`) that
mirrors the behaviour described here.

## Server -> client

### `state` (light state)

Sent to a client right after it connects, and to all clients after every
change (coalesced, at most 20 per second).

```json
{"type":"state","master":230,"blackout":false,"strobe":0,
 "spots":[[255,96,0,0],[255,0,60,40],[0,90,255,0],[255,140,40,120]],
 "dims":[255,255,200,255],
 "dmx":[230,255,96,0,0,255,0,60,40,0,71,200,0,255,140,40,120,0]}
```

| Field      | Meaning                                                              |
|------------|----------------------------------------------------------------------|
| `master`   | 0-255, lamp channel 1 (overall dimmer)                               |
| `blackout` | `true` = all 18 channels are sent as 0, the rest of the state is kept |
| `strobe`   | 0-255, lamp channel 18 (0 = off). Always 0 after power-up            |
| `spots`    | 4 × `[R,G,B,W]`, 0-255 each: the colour of each spot                |
| `dims`     | 4 × 0-255: brightness per spot, applied by the node                  |
| `dmx`      | the 18 values the node has put into its DMX send buffer, starting at the start address |

Channel values: ch1 = `master`, ch2-17 = `round(colour × dim / 255)`,
ch18 = `strobe`; all 0 during blackout.

### `state` (scene list)

Sent to a client right after it connects, and to all clients after every scene
operation. The page merges it into its state, like the light state above.

```json
{"type":"state","scenes":[{"name":"Warm","master":200,"spots":[[...],[...],[...],[...]],"dims":[255,255,255,255]}]}
```

Scenes are listed in their stored order: new scenes are appended, `move` changes the
order. The order survives a restart.

### `info`

Sent right after connecting, every 5 s, and immediately after a `config`
message.

```json
{"type":"info","info":{"version":"0.1.0","ip":"192.168.178.57","rssi":-58,
 "temp":43.5,"uptime":3720,"fps":100.0,"ssid":"Heimnetz","addr":1,
 "mode":"sta","frame":"short","interval":10,"white":[255,255,255]}}
```

| Field      | Meaning                                                                 |
|------------|-------------------------------------------------------------------------|
| `version`  | firmware version                                                        |
| `ip`       | address in the home network, or `192.168.4.1` without one               |
| `rssi`     | home network signal in dBm, `null` when not connected                   |
| `temp`     | chip temperature in °C; omitted if the sensor is unavailable           |
| `uptime`   | seconds since start                                                     |
| `fps`      | measured DMX frames per second                                          |
| `ssid`     | configured home network, `""` if none                                   |
| `addr`     | DMX start address (1-495)                                               |
| `white`    | lamp calibration `[R,G,B]`, see `config`                                |
| `mode`     | `sta` = home network only, `ap` = setup WLAN only (no home network configured), `apsta` = home network configured but not reachable, setup WLAN on as well |
| `frame`    | `short` = only as many slots as needed, `full` = always 512 slots       |
| `interval` | time between two DMX frames in ms                                       |

### `error`

Sent only to the client whose message was rejected.

```json
{"type":"error","msg":"Höchstens 16 Szenen."}
```

`msg` is German text meant to be shown to the user as is.

## Client -> server

### `set`

Any combination of the fields below. `spot` is required with `rgbw` or `dim`
and is `0`-`3` or `"all"`.

```json
{"type":"set","master":200}
{"type":"set","blackout":true}
{"type":"set","strobe":0}
{"type":"set","spot":2,"rgbw":[255,0,0,0]}
{"type":"set","spot":"all","dim":128}
```

Numbers are rounded and clamped to 0-255. Wrong types are rejected with an
`error`.

### `scene`

```json
{"type":"scene","op":"save","name":"Party"}
{"type":"scene","op":"load","name":"Party"}
{"type":"scene","op":"delete","name":"Party"}
{"type":"scene","op":"move","name":"Party","to":0}
{"type":"scene","op":"save","name":"Party","master":200,"spots":[[r,g,b,w],[...],[...],[...]],"dims":[255,255,255,255],"to":2}
```

- `save` stores `master`, `spots` and `dims` (not blackout, not strobe). An
  existing scene with the same name is overwritten and keeps its position.
- `save` with `master`, `spots` and `dims` stores these values instead of the
  current light (the page uses it to undo an overwrite or a delete). All three
  must be present, or none. With `to`, the scene is also moved to that position.
- `move` puts the scene at list position `to` (0-based, clamped to the end of
  the list). An unknown name is an error. `to` with `load` or `delete` is an
  error, too.
- `load` restores those values and ends a blackout. Strobe is left as it is.
- The scene list is sent to all clients after every scene message that could be
  parsed, also after an error. After any message that is rejected before that
  (malformed, invalid name), the sender alone gets the scene list. So every
  scene message is answered with exactly one scene list.
- At most 16 scenes. Names: 1-24 characters, at most 96 bytes of UTF-8, no
  control characters, not only spaces. Invalid names are rejected, never
  shortened.

### `config`

Any combination of:

```json
{"type":"config","addr":1,"frame":"short","interval":10,"white":[150,172,134]}
```

- `addr`: 1-495, rounded and clamped.
- `frame`: `"short"` or `"full"`.
- `interval`: ms between frames, clamped to 1000 at most and at least the
  length of one frame plus 1 ms (short frame at address 1: 3 ms; 512 slots:
  24 ms).
- `white`: lamp calibration, three values 0-255: the mix of red, green and blue
  that looks like the white LEDs at full level. The node only stores it; the
  page uses it to move the pale part of a colour to the white LEDs without
  changing brightness or tint. Default `[255,255,255]`.

The answer is an `info` message to all clients.

## HTTP

| Method | Path              | Body / answer                                                            |
|--------|-------------------|--------------------------------------------------------------------------|
| GET    | `/`               | the page, gzip-compressed                                                |
| GET    | `/api/wifi/scan`  | runs a new scan (about 2 s), answers `[{"ssid":"…","rssi":-52}, …]`, strongest first. `?cached=1` answers the last result at once |
| POST   | `/api/wifi`       | `{"ssid":"…","pass":"…"}`; stores the home network and connects to it after answering `{"ok":true}` |
| POST   | `/api/selftest`   | runs the DMX self-test, answers its result (below)                       |
| POST   | `/api/reboot`     | answers `{"ok":true}`, then restarts                                     |
| POST   | `/api/ota`        | firmware update; not available yet: answers 501                          |

Self-test result:

```json
{"ok":true,"frames":5,"mismatches":0,"break_us":178,"mab_us":17,
 "interval_us":10002,"min_gap_us":9880,"slots":18,"msg":"…"}
```

The self-test reads the node's own DMX output back at the chip pin. It proves
timing and data leave the chip correctly; it cannot see the RS485 driver chip,
the cable or the lamp.

## Captive portal

While the setup WLAN `Pocket-DMX-Setup` is on, the node answers every DNS
query with `192.168.4.1`. Unknown paths are redirected (302) to
`http://192.168.4.1/` when the `Host` header names some other server, so phones
open the page on their own. Requests for the node itself get a 404.
