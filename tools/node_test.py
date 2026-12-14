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
    # the checks below expect uncorrected colours: no white balance while testing
    await a.send(json.dumps({"type": "config", "white": [255, 255, 255], "white_level": 255}))
    await recv_until(b, lambda m: m["type"] == "info" and m["info"]["white"][0] == [255, 255, 255])
    try:
        await run_checks(a, b, orig, info)
    finally:
        # on a fresh connection: the test's own ones may be gone after an error
        async with websockets.connect(WS, origin=BASE) as r:
            await initial(r)
            for i in range(4):
                await r.send(json.dumps({"type": "config", "spot": i, "white": info["white"][i], "white_level": info["white_level"][i]}))
            m = await recv_until(r, lambda m: m["type"] == "info" and m["info"]["white"] == info["white"]
                                 and m["info"]["white_level"] == info["white_level"])
            check("owner's white balance restored", m is not None, info["white"])
        for ws in (a, b):
            try:
                await ws.close()
            except Exception:
                pass

    fails = [n for n, ok in results if not ok]
    print(f"\n{len(results) - len(fails)}/{len(results)} passed" + (f"; FAILED: {fails}" if fails else ""))


async def run_checks(a, b, orig, info):

    # set on A -> B sees it, dmx readback correct
    await a.send(json.dumps({"type": "set", "play": False}))    # a running sequence would hide the colour
    v = 86 if orig["spots"][0] == [85, 85, 85, 85] else 85      # must differ, or nothing is sent
    await a.send(json.dumps({"type": "set", "spot": 0, "rgbw": [v] * 4, "dim": 255}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "dmx" in m and m["spots"][0] == [v] * 4)
    check("B receives A's change", m is not None)
    if m:
        check("dmx readback spot1", m["dmx"][1:5] == [v] * 4, m["dmx"][:6])
    await a.send(json.dumps({"type": "set", "spot": 1, "dim": 128}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "dims" in m and m["dims"][1] == 128)
    if m:
        exp = [(v * 128 + 127) // 255 for v in m["spots"][1]]
        check("per-spot dim applied", m["dmx"][5:9] == exp, f"{m['dmx'][5:9]} vs {exp}")
    # bad message -> error only to sender
    await a.send(json.dumps({"type": "set", "master": "x"}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("error on bad set", e is not None and e.get("code") == "invalid", e)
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
    check("self-test answer carries result and limit", st == 200 and r.get("result") == "ok" and r.get("min_gap_limit_us") == 1204, r)
    # a too short WiFi password is refused before anything is stored
    st, body = http("POST", "/api/wifi", {"ssid": "x", "pass": "short"})
    check("wifi: short password -> pass_length", st == 400 and json.loads(body).get("code") == "pass_length", (st, body))

    # --- scenes ---
    await a.send(json.dumps({"type": "scene", "op": "save", "name": "Testszene ä"}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "scenes" in m
                         and any(s["name"] == "Testszene ä" for s in m["scenes"]))
    check("scene saved, broadcast to B", m is not None)
    await a.send(json.dumps({"type": "scene", "op": "load", "name": "nicht da"}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("load unknown scene -> scene_gone", e is not None and e.get("code") == "scene_gone", e)
    # save with explicit values, move, order
    names = lambda m: [s["name"] for s in m["scenes"]]
    has_list = lambda m: m["type"] == "state" and "scenes" in m
    vals = {"master": 12, "spots": [[1, 2, 3, 4], [5, 6, 7, 8], [9, 10, 11, 12], [13, 14, 15, 16]], "dims": [255, 128, 0, 1]}
    await a.send(json.dumps({"type": "scene", "op": "save", "name": "Testszene 2", "to": 0, **vals}))
    m = await recv_until(b, lambda m: has_list(m) and "Testszene 2" in names(m))
    s2 = m and next(s for s in m["scenes"] if s["name"] == "Testszene 2")
    hexc = lambda c: "".join(f"{v:02x}" for v in c)
    check("save with values (old form) and position", m is not None and names(m)[0] == "Testszene 2"
          and s2["master"] == 12 and s2["dims"] == vals["dims"]
          and [q["c"] for q in s2["seq"]] == [[hexc(c)] for c in vals["spots"]], m and names(m))
    n = len(m["scenes"]) if m else 0
    await a.send(json.dumps({"type": "scene", "op": "move", "name": "Testszene ä", "to": 0}))
    m = await recv_until(b, lambda m: has_list(m) and names(m)[:2] == ["Testszene ä", "Testszene 2"])
    check("move to front", m is not None)
    await a.send(json.dumps({"type": "scene", "op": "move", "name": "Testszene ä", "to": 99}))
    m = await recv_until(b, lambda m: has_list(m) and names(m)[-1] == "Testszene ä" and names(m)[0] == "Testszene 2")
    check("move past the end is clamped", m is not None and len(m["scenes"]) == n)
    await a.send(json.dumps({"type": "scene", "op": "move", "name": "nicht da", "to": 0}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("move unknown scene -> scene_gone", e is not None and e.get("code") == "scene_gone", e)
    await a.send(json.dumps({"type": "scene", "op": "save", "name": "x", "master": 1}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("save with incomplete values -> invalid", e is not None and e.get("code") == "invalid", e)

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

    # white balance per spot: stored at full scale with its level, broadcast
    await a.send(json.dumps({"type": "config", "spot": 1, "white": [1, 2, 3], "white_level": 9}))
    m = await recv_until(b, lambda m: m["type"] == "info" and m["info"]["white"][1] == [85, 170, 255])
    check("white balance of one spot stored and broadcast", m is not None and m["info"]["white_level"][1] == 9
          and m["info"]["white"][0] == [255, 255, 255], m and m["info"])
    # it corrects the white part of spot 1's colour, before the spot brightness
    await a.send(json.dumps({"type": "set", "spot": 0, "rgbw": [255, 255, 255, 7], "dim": 255}))
    await a.send(json.dumps({"type": "config", "spot": 0, "white": [218, 255, 169], "white_level": 198}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "dmx" in m and m["dmx"][1:5] == [218, 255, 169, 7])
    check("white balance corrects the output", m is not None)
    # comparison on the lamp: spot 3 the mix, the others their white LEDs; the light itself stays
    await a.send(json.dumps({"type": "cal", "spot": 2, "show": [10, 20, 30]}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "dmx" in m and m["dmx"][9:13] == [10, 20, 30, 0])
    check("comparison shown", m is not None and m["dmx"][0] == 255 and m["dmx"][1:5] == [0, 0, 0, 255]
          and m["spots"][0] == [255, 255, 255, 7], m and m["dmx"])
    await a.send(json.dumps({"type": "cal", "show": None}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "dmx" in m and m["dmx"][1:5] == [218, 255, 169, 7])
    check("comparison ended, light back", m is not None)
    await a.send(json.dumps({"type": "cal", "spot": 0, "show": [1, 2, 3]}))
    await recv_until(b, lambda m: m["type"] == "state" and "dmx" in m and m["dmx"][1:4] == [1, 2, 3])
    m = await recv_until(b, lambda m: m["type"] == "state" and "dmx" in m and m["dmx"][1:5] == [218, 255, 169, 7], timeout=20)
    check("comparison ends by itself without renewal", m is not None)
    await a.send(json.dumps({"type": "config", "white": [255, 255, 255], "white_level": 255}))
    await recv_until(b, lambda m: m["type"] == "info" and m["info"]["white"][0] == [255, 255, 255])

    # rename: content and position stay; a taken name is refused
    await a.send(json.dumps({"type": "scene", "op": "rename", "name": "Testszene 2", "new": "Testszene 3"}))
    m = await recv_until(b, lambda m: has_list(m) and "Testszene 3" in names(m) and "Testszene 2" not in names(m))
    s3 = m and next(s for s in m["scenes"] if s["name"] == "Testszene 3")
    check("rename keeps content and position", m is not None and names(m)[0] == "Testszene 3" and s3["master"] == 12)
    await a.send(json.dumps({"type": "scene", "op": "rename", "name": "Testszene 3", "new": "Testszene ä"}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("rename to a taken name -> name_taken", e is not None and e.get("code") == "name_taken", e)
    await a.send(json.dumps({"type": "scene", "op": "rename", "name": "Testszene 3", "new": "Testszene 2"}))
    await recv_until(b, lambda m: has_list(m) and "Testszene 2" in names(m))

    for nm in ("Testszene ä", "Testszene 2"):
        await a.send(json.dumps({"type": "scene", "op": "delete", "name": nm}))
    m = await recv_until(b, lambda m: has_list(m) and not any(x.startswith("Testszene") for x in names(m)))
    check("scenes deleted", m is not None)

    # --- colour sequences ---
    seq = {"c": ["ff000000", "00ff0000", "0000ff00"], "t": 300, "f": 0}
    await a.send(json.dumps({"type": "set", "spot": 0, "seq": seq, "cur": 1, "dim": 255}))
    await a.send(json.dumps({"type": "set", "master": 255, "blackout": False, "play": True}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "seq" in m and m["seq"][0] == seq and m["cur"][0] == 1)
    check("sequence set, broadcast to B", m is not None and m["spots"][0] == [0, 255, 0, 0] and m["play"] is True,
          m and m.get("pos"))
    seen = set()
    end = time.monotonic() + 2.5
    k = 0
    while time.monotonic() < end:
        # a small real change makes the node send its state, which carries the DMX read-back
        k += 1
        await a.send(json.dumps({"type": "set", "spot": 3, "dim": 254 + k % 2}))
        m = await recv_until(a, lambda m: m["type"] == "state" and "dmx" in m, 0.5)
        if m:
            seen.add(tuple(m["dmx"][1:4]))
        await asyncio.sleep(0.1)
    check("DMX values follow the running sequence", {(255, 0, 0), (0, 255, 0), (0, 0, 255)} <= seen, sorted(seen))
    await a.send(json.dumps({"type": "set", "play": False}))
    m = await recv_until(b, lambda m: m["type"] == "state" and m.get("play") is False)
    await asyncio.sleep(0.3)
    await a.send(json.dumps({"type": "set", "spot": 3, "dim": 253}))
    m = await recv_until(a, lambda m: m["type"] == "state" and "dmx" in m and m["dims"][3] == 253)
    check("stopped: the selected colour", m is not None and m["dmx"][1:5] == [0, 255, 0, 0], m and m["dmx"][1:5])
    st, r = selftest()
    check("self-test with a stopped sequence", st == 200 and r.get("ok"), r.get("msg") if st == 200 else r)
    await a.send(json.dumps({"type": "set", "play": True}))
    st, r = selftest()
    check("self-test while a sequence runs", st == 200 and r.get("ok"), r.get("msg") if st == 200 else r)

    # a start shows the first colour at full strength, even with slow full fading
    await a.send(json.dumps({"type": "set", "spot": 0, "seq": {"c": ["ff000000", "0000ff00"], "t": 60000, "f": 100}, "cur": 0}))
    await a.send(json.dumps({"type": "set", "play": False}))
    await recv_until(b, lambda m: m["type"] == "state" and m.get("play") is False)
    await a.send(json.dumps({"type": "set", "play": True}))
    await asyncio.sleep(0.5)
    await a.send(json.dumps({"type": "set", "spot": 3, "dim": 252}))
    m = await recv_until(a, lambda m: m["type"] == "state" and "dmx" in m and m["dims"][3] == 252)
    check("start: first colour at full strength", m is not None and m["dmx"][1] >= 245 and m["dmx"][3] <= 10, m and m["dmx"][1:5])

    # scene with sequences, undo message of the largest size
    big = {"c": [f"{k:02x}{k:02x}{k:02x}{k:02x}" for k in range(8)], "t": 60000, "f": 100}
    name = "😀" * 24
    await a.send(json.dumps({"type": "scene", "op": "save", "name": name, "master": 200, "dims": [255] * 4,
                             "seq": [big] * 4, "to": 0}, ensure_ascii=False))
    m = await recv_until(b, lambda m: has_list(m) and name in names(m))
    sc = m and next(s for s in m["scenes"] if s["name"] == name)
    check("largest undo message accepted", sc is not None and sc["seq"][3] == big)
    await a.send(json.dumps({"type": "scene", "op": "load", "name": name}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "seq" in m and m["seq"][2] == big and m["cur"] == [0, 0, 0, 0])
    check("scene with sequences loads, first colours selected", m is not None and m["play"] is True)
    await a.send(json.dumps({"type": "scene", "op": "delete", "name": name}))
    m = await recv_until(b, lambda m: has_list(m) and name not in names(m))
    check("scene with sequences deleted", m is not None)

    # many full scenes: the list arrives complete, memory stays fine
    made = [f"Voll {k}" for k in range(16 - len(names(m) if m else []))]
    for nm in made:
        await a.send(json.dumps({"type": "scene", "op": "save", "name": nm, "master": 1, "dims": [1] * 4, "seq": [big] * 4}))
        await recv_until(b, lambda m: has_list(m) and nm in names(m))
    c = await websockets.connect(WS, origin=BASE, max_size=None)
    ic = await initial(c)
    lst = ic.get("scenes", {}).get("scenes", [])
    check("full scene list arrives complete on connect", len(lst) == 16 and all(len(q["c"]) == 8 for s in lst if s["name"] in made for q in s["seq"]),
          f"{len(lst)} scenes")
    info2 = ic.get("info", {}).get("info", {})
    check("free memory with 16 full scenes", info2.get("heap_min", 0) > 40000, f"free {info2.get('heap')}, lowest {info2.get('heap_min')}")
    await c.close()
    await a.send(json.dumps({"type": "scene", "op": "save", "name": "Voll 99"}))
    e = await recv_until(a, lambda m: m["type"] == "error")
    check("17th scene -> scenes_full", e is not None and e.get("code") == "scenes_full", e)
    for nm in made:
        await a.send(json.dumps({"type": "scene", "op": "delete", "name": nm}))
        await recv_until(b, lambda m: has_list(m) and nm not in names(m))

    # --- restore original light ---
    for i in range(4):
        q = orig.get("seq", [None] * 4)[i]
        msg = {"type": "set", "spot": i, "dim": orig["dims"][i]}
        if q:
            msg.update(seq=q, cur=orig["cur"][i])
        else:
            msg.update(rgbw=orig["spots"][i])
        await a.send(json.dumps(msg))
    await a.send(json.dumps({"type": "set", "master": orig["master"], "strobe": 0, "blackout": orig["blackout"],
                             "play": orig.get("play", True)}))
    m = await recv_until(b, lambda m: m["type"] == "state" and "spots" in m and m["spots"] == orig["spots"]
                         and m["master"] == orig["master"] and m["dims"] == orig["dims"])
    check("original light restored", m is not None)


asyncio.run(main())
