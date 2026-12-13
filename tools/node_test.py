#!/usr/bin/env python3
"""Black-box tests against a running Pocket DMX node (stage 1)."""
import asyncio, json, sys, time, urllib.request, urllib.error
import websockets

HOST = sys.argv[1] if len(sys.argv) > 1 else "pocket-dmx.local"
BASE = f"http://{HOST}"
WS = f"ws://{HOST}/ws"
results = []


def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + (f"  [{detail}]" if detail else ""), flush=True)


def http(method, path, body=None, headers=None, timeout=10):
    h = {"Content-Type": "application/json"}
    if headers is not None:
        h = headers
    data = json.dumps(body).encode() if body is not None else (b"{}" if method == "POST" else None)
    req = urllib.request.Request(BASE + path, data=data, method=method, headers=h)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.status, r.read()
    except urllib.error.HTTPError as e:
        return e.code, e.read()


def selftest():
    st, b = http("POST", "/api/selftest", timeout=15)
    return st, json.loads(b) if st == 200 else b


async def recv_until(ws, pred, timeout=3.0):
    end = time.monotonic() + timeout
    while True:
        left = end - time.monotonic()
        if left <= 0:
            return None
        try:
            m = json.loads(await asyncio.wait_for(ws.recv(), left))
        except asyncio.TimeoutError:
            return None
        if pred(m):
            return m


async def initial(ws):
    got = {}
    end = time.monotonic() + 3
    while time.monotonic() < end and not ("light" in got and "scenes" in got and "info" in got):
        try:
            m = json.loads(await asyncio.wait_for(ws.recv(), end - time.monotonic()))
        except asyncio.TimeoutError:
            break
        if m["type"] == "state" and "master" in m:
            got["light"] = m
        elif m["type"] == "state" and "scenes" in m:
            got["scenes"] = m
        elif m["type"] == "info":
            got["info"] = m
    return got


async def main():
    # --- page and security ---
    st, body = http("GET", "/", headers={})
    check("page served", st == 200 and len(body) > 5000, f"{st} {len(body)} bytes")
    st, _ = http("GET", "/api/wifi/scan?cached=1", headers={"Host": "evil.example"})
    check("foreign Host rejected on /api", st == 403, st)
    st, _ = http("POST", "/api/selftest", headers={"Content-Type": "text/plain"})
    check("non-JSON POST rejected", st == 415, st)
    try:
        async with websockets.connect(WS, origin="http://evil.example", open_timeout=3):
            check("foreign Origin WS rejected", False)
    except Exception as e:
        check("foreign Origin WS rejected", True, type(e).__name__)

    # --- two clients ---
    a = await websockets.connect(WS, origin=BASE)
    b = await websockets.connect(WS, origin=BASE)
    ia, ib = await initial(a), await initial(b)
    check("client A initial state/scenes/info", len(ia) == 3, list(ia))
    check("client B initial state/scenes/info", len(ib) == 3, list(ib))
    orig = ia["light"]
    info = ia["info"]["info"]
    print("info:", info)
    check("info mode sta", info.get("mode") == "sta", info.get("mode"))
    check("fps about 100", 90 <= info.get("fps", 0) <= 110, info.get("fps"))

    # set on A -> B sees it, dmx readback correct
    await a.send(json.dumps({"type": "set", "spot": 0, "rgbw": [85, 85, 85, 85], "dim": 255}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "dmx" in m and m["spots"][0] == [85, 85, 85, 85])
    check("B receives A's change", m is not None)
    if m:
        check("dmx readback spot1", m["dmx"][1:5] == [85, 85, 85, 85], m["dmx"][:6])
    await a.send(json.dumps({"type": "set", "spot": 1, "dim": 128}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "dims" in m and m["dims"][1] == 128)
    if m:
        exp = [(v * 128 + 127) // 255 for v in m["spots"][1]]
        check("per-spot dim applied", m["dmx"][5:9] == exp, f"{m['dmx'][5:9]} vs {exp}")
    # bad message -> error only to sender
    await a.send(json.dumps({"type": "set", "master": "x"}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("error on bad set", e is not None, e and e.get("msg"))
    # all spots 0x55 for edge-dense self-test
    await a.send(json.dumps({"type": "set", "spot": "all", "rgbw": [85, 85, 85, 85], "dim": 255}))
    await a.send(json.dumps({"type": "set", "master": 85, "strobe": 85, "blackout": False}))
    await asyncio.sleep(0.3)

    # --- self-tests ---
    for i in range(3):
        st, r = selftest()
        check(f"self-test #{i+1} short/10ms", st == 200 and r.get("ok"), r if st != 200 else
              f"break {r['break_us']} mab {r['mab_us']} int {r['interval_us']} frames {r['frames']} bad {r['mismatches']}")
    # full frame
    await a.send(json.dumps({"type": "config", "frame": "full", "interval": 10}))
    m = await recv_until(a, lambda m: m["type"] == "info" and m["info"]["frame"] == "full")
    check("full frame clamps interval to 24", m and m["info"]["interval"] == 24 and m["info"]["frame"] == "full",
          m and m["info"])
    st, r = selftest()
    check("self-test full/24ms", st == 200 and r.get("ok"), r if st != 200 else
          f"break {r['break_us']} mab {r['mab_us']} int {r['interval_us']} frames {r['frames']} bad {r['mismatches']} slots {r['slots']}")
    # address 100, fastest rate
    await a.send(json.dumps({"type": "config", "frame": "short", "addr": 100, "interval": 1}))
    m = await recv_until(a, lambda m: m["type"] == "info" and m["info"]["addr"] == 100)
    check("addr 100 interval clamped", m and m["info"]["interval"] >= 6, m and m["info"])
    st, r = selftest()
    check("self-test addr100 fastest", st == 200 and r.get("ok"), r if st != 200 else
          f"break {r['break_us']} mab {r['mab_us']} int {r['interval_us']} frames {r['frames']} bad {r['mismatches']} slots {r['slots']}")
    # 1000 ms
    await a.send(json.dumps({"type": "config", "addr": 1, "interval": 1000}))
    await recv_until(a, lambda m: m["type"] == "info" and m["info"]["interval"] == 1000)
    st, r = selftest()
    check("self-test 1000ms", st == 200 and r.get("ok"), r if st != 200 else
          f"break {r['break_us']} mab {r['mab_us']} int {r['interval_us']} frames {r['frames']} bad {r['mismatches']}")
    # restore default config
    await a.send(json.dumps({"type": "config", "addr": 1, "frame": "short", "interval": 10}))
    m = await recv_until(a, lambda m: m["type"] == "info" and m["info"]["interval"] == 10 and m["info"]["addr"] == 1)
    check("config restored", m is not None)
    st, r = selftest()
    check("self-test after restore", st == 200 and r.get("ok"), r.get("msg") if st == 200 else r)

    # --- scenes ---
    await a.send(json.dumps({"type": "scene", "op": "save", "name": "Testszene ä"}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "scenes" in m
                         and any(s["name"] == "Testszene ä" for s in m["scenes"]))
    check("scene saved, broadcast to B", m is not None)
    await a.send(json.dumps({"type": "scene", "op": "load", "name": "nicht da"}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("load unknown scene -> error", e is not None, e and e.get("msg"))
    # save with explicit values, move, order
    names = lambda m: [s["name"] for s in m["scenes"]]
    has_list = lambda m: m["type"] == "state" and "scenes" in m
    vals = {"master": 12, "spots": [[1, 2, 3, 4], [5, 6, 7, 8], [9, 10, 11, 12], [13, 14, 15, 16]], "dims": [255, 128, 0, 1]}
    await a.send(json.dumps({"type": "scene", "op": "save", "name": "Testszene 2", "to": 0, **vals}))
    m = await recv_until(b, lambda m: has_list(m) and "Testszene 2" in names(m))
    s2 = m and next(s for s in m["scenes"] if s["name"] == "Testszene 2")
    check("save with values and position", m is not None and names(m)[0] == "Testszene 2"
          and all(s2[k] == v for k, v in vals.items()), m and names(m))
    n = len(m["scenes"]) if m else 0
    await a.send(json.dumps({"type": "scene", "op": "move", "name": "Testszene ä", "to": 0}))
    m = await recv_until(b, lambda m: has_list(m) and names(m)[:2] == ["Testszene ä", "Testszene 2"])
    check("move to front", m is not None)
    await a.send(json.dumps({"type": "scene", "op": "move", "name": "Testszene ä", "to": 99}))
    m = await recv_until(b, lambda m: has_list(m) and names(m)[-1] == "Testszene ä" and names(m)[0] == "Testszene 2")
    check("move past the end is clamped", m is not None and len(m["scenes"]) == n)
    await a.send(json.dumps({"type": "scene", "op": "move", "name": "nicht da", "to": 0}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("move unknown scene -> error", e is not None, e and e.get("msg"))
    await a.send(json.dumps({"type": "scene", "op": "save", "name": "x", "master": 1}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("save with incomplete values -> error", e is not None, e and e.get("msg"))

    # a rejected message is answered with an error and the scene list for the sender
    await a.send('{"type":"scene","op":"save","name":"a\\tb"}')
    got_err = got_list = False
    end = time.monotonic() + 3
    while time.monotonic() < end and not (got_err and got_list):
        try:
            m = json.loads(await asyncio.wait_for(a.recv(), 1))
        except asyncio.TimeoutError:
            continue
        got_err = got_err or m["type"] == "error"
        got_list = got_list or has_list(m)
    check("rejected message -> error and scene list", got_err and got_list)

    # white calibration: set, read back, restore
    await a.send(json.dumps({"type": "config", "white": [1, 2, 3]}))
    m = await recv_until(b, lambda m: m["type"] == "info" and m["info"].get("white") == [1, 2, 3])
    check("white calibration stored and broadcast", m is not None)
    await a.send(json.dumps({"type": "config", "white": info["white"]}))
    m = await recv_until(b, lambda m: m["type"] == "info" and m["info"].get("white") == info["white"])
    check("white calibration restored", m is not None, info["white"])

    for nm in ("Testszene ä", "Testszene 2"):
        await a.send(json.dumps({"type": "scene", "op": "delete", "name": nm}))
    m = await recv_until(b, lambda m: has_list(m) and not any(x.startswith("Testszene") for x in names(m)))
    check("scenes deleted", m is not None)

    # --- restore original light ---
    for i in range(4):
        await a.send(json.dumps({"type": "set", "spot": i, "rgbw": orig["spots"][i], "dim": orig["dims"][i]}))
    await a.send(json.dumps({"type": "set", "master": orig["master"], "strobe": 0, "blackout": orig["blackout"]}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "spots" in m and m["spots"] == orig["spots"]
                         and m["master"] == orig["master"] and m["dims"] == orig["dims"])
    check("original light restored", m is not None)
    await a.close(); await b.close()

    fails = [n for n, ok in results if not ok]
    print(f"\n{len(results) - len(fails)}/{len(results)} passed" + (f"; FAILED: {fails}" if fails else ""))


asyncio.run(main())
