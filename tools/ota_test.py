#!/usr/bin/env python3
"""Tests of the firmware update over WiFi against a running node.

    python3 -I tools/ota_test.py [host] [firmware.bin]

host defaults to pocket-dmx.local, the file to build/esp32-pocket-dmx.bin (the build id the node
reports afterwards must be the file's). The node restarts once or twice; the lamp goes dark
for a few seconds each time.

- refused before anything is written: no firmware (fixed bytes), another project's firmware,
  wrong content type, foreign host name (DNS rebinding), too large
- a damaged file (one byte changed) is written but refused at the end; the old firmware keeps running
- an upload that breaks off does not block the next update
- a good update: answer 200, a second one right after is refused, the node restarts and comes back
  with light and scenes unchanged; while the new firmware is on trial, a further update is refused
"""
import asyncio
import http.client
import json
import os
import sys
import time

import websockets

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOST = sys.argv[1] if len(sys.argv) > 1 else "pocket-dmx.local"
FW = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, "build", "esp32-pocket-dmx.bin")
fails = []


def check(name, ok, info=""):
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {info}"))
    if not ok:
        fails.append(name)


def post(body, ctype="application/octet-stream", host=HOST, length=None, timeout=120, origin=None):
    """POST /api/ota; returns (status, json or None), or (None, error text) if the connection failed."""
    c = http.client.HTTPConnection(HOST, 80, timeout=timeout)
    try:
        c.putrequest("POST", "/api/ota", skip_host=True)
        c.putheader("Host", host)
        c.putheader("Content-Type", ctype)
        if origin:
            c.putheader("Origin", origin)
        c.putheader("Content-Length", str(len(body) if length is None else length))
        c.endheaders()
        c.send(body)
        r = c.getresponse()
        data = r.read()
        try:
            return r.status, json.loads(data)
        except ValueError:
            return r.status, None
    except OSError as e:
        return None, repr(e)
    finally:
        c.close()


def cut_off(body, part):
    """Send the headers and only part of the body, then drop the connection."""
    c = http.client.HTTPConnection(HOST, 80, timeout=30)
    c.putrequest("POST", "/api/ota", skip_host=True)
    c.putheader("Host", HOST)
    c.putheader("Content-Type", "application/octet-stream")
    c.putheader("Content-Length", str(len(body)))
    c.endheaders()
    c.send(body[:part])
    c.sock.close()


async def snapshot(timeout=90):
    """State, scenes and info from the node; waits until it answers."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        try:
            async with websockets.connect(f"ws://{HOST}/ws", origin=f"http://{HOST}", max_size=None, open_timeout=5) as w:
                got = {}
                while len(got) < 3:
                    m = json.loads(await asyncio.wait_for(w.recv(), 5))
                    key = "scenes" if m["type"] == "state" and "scenes" in m else m["type"]
                    got.setdefault(key, m)
                return got
        except (OSError, asyncio.TimeoutError, websockets.exceptions.WebSocketException):
            await asyncio.sleep(2)
    return None


def light(s):
    st = s["state"]
    return {k: st.get(k) for k in ("master", "blackout", "dims", "seq", "play")}


async def main():
    fw = open(FW, "rb").read()
    print(f"node {HOST}, file {FW} ({len(fw)} bytes)")
    before = await snapshot()
    if not before:
        sys.exit("node does not answer")
    build = before["info"]["info"].get("build")
    check("node reports a build id", bool(build), before["info"]["info"])

    st, r = post(bytes(range(256)) * 800)                       # fixed bytes: never starts with 0xE9
    check("no firmware -> 400 bad_image", st == 400 and r and r.get("code") == "bad_image", (st, r))
    other = bytearray(fw)
    other[80:112] = b"another-project".ljust(32, b"\0")
    st, r = post(bytes(other))
    check("other project -> 400 bad_image", st == 400 and r and r.get("code") == "bad_image", (st, r))
    st, r = post(fw[:4096], ctype="application/macbinary")
    check("wrong content type -> 415", st == 415, (st, r))
    st, r = post(fw[:4096], host="pocket-dmx.evil.example")
    check("foreign host name -> 403", st == 403, (st, r))
    st, r = post(fw[:4096], origin="http://evil.example")
    check("foreign page (Origin) -> 403", st == 403, (st, r))
    st, r = post(fw[:4096], length=8 * 1024 * 1024)            # the server waits for some body first
    # refused at once; the node does not read megabytes just to answer, so the answer may be lost in the
    # reset of the connection (the page checks the size before uploading)
    check("too large -> refused (413 or reset)", (st == 413 and r and r.get("code") == "too_big") or (st is None and "reset" in str(r).lower()), (st, r))
    damaged = bytearray(fw)
    damaged[len(fw) // 2] ^= 0xFF
    st, r = post(bytes(damaged))
    check("damaged file -> 400 damaged", st == 400 and r and r.get("code") == "damaged", (st, r))
    cut_off(fw, len(fw) // 3)
    time.sleep(2)
    s = await snapshot()
    check("still the same firmware after the refusals", s and s["info"]["info"].get("build") == build
          and s["info"]["info"]["uptime"] >= before["info"]["info"]["uptime"], s and s["info"]["info"])

    t0 = time.monotonic()
    st, r = post(fw)
    check("good update -> 200", st == 200 and r == {"ok": True}, (st, r))
    st2, r2 = post(fw[:4096])
    check("second update right after is refused", st2 != 200, (st2, r2))
    print(f"   upload took {time.monotonic() - t0:.1f} s; waiting for the restart")
    time.sleep(5)
    after = await snapshot()
    info = after and after["info"]["info"]
    check("node is back after the update", info is not None and info["uptime"] < 60, info)
    if after:
        check("the uploaded firmware runs", info.get("build") == fw[176:180].hex(), (info.get("build"), fw[176:180].hex()))
        check("light unchanged", light(after) == light(before), (light(before), light(after)))
        check("scenes unchanged", after["scenes"]["scenes"] == before["scenes"]["scenes"])
        check("new firmware reports its trial", info.get("trial") is True or info["uptime"] >= 30, info)
        if info["uptime"] < 25:
            st, r = post(fw[:4096])
            check("update while the new firmware is on trial -> 409 ota_busy", st == 409 and r and r.get("code") == "ota_busy", (st, r))
        else:
            print("   (node came back too late to test the trial period)")
    print(f"\n{'all passed' if not fails else f'{len(fails)} failed'}")
    sys.exit(1 if fails else 0)


asyncio.run(main())
