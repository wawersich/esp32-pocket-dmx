#!/usr/bin/env python3
"""Make the README pictures of the web page, one per language.

    python3 tools/readme_screenshots.py

Opens main/web/index.html in headless Chromium (demo mode, no node needed), takes two phone
screens (top of the page, and the scenes with one loaded) and puts them side by side into
docs/images/screenshot-de.png and docs/images/screenshot-en.png.
Needs `chromium` on the PATH and the Python package `websockets`.
"""
import asyncio
import base64
import json
import os
import shutil
import subprocess
import tempfile
import urllib.request

import websockets

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PAGE = os.path.join(ROOT, "main", "web", "index.html")
OUT = os.path.join(ROOT, "docs", "images")
PORT = 9541
PHONE_W, PHONE_H = 390, 844


class Chrome:
    def __init__(self):
        self.prof = tempfile.mkdtemp(prefix="pdmx-shot-")
        self.p = subprocess.Popen(["chromium", "--headless", "--disable-gpu", "--no-sandbox",
                                   f"--remote-debugging-port={PORT}", f"--user-data-dir={self.prof}", "about:blank"],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.n = 0

    async def start(self):
        for _ in range(100):
            try:
                tabs = json.load(urllib.request.urlopen(f"http://127.0.0.1:{PORT}/json"))
                break
            except OSError:
                await asyncio.sleep(0.2)
        else:
            raise RuntimeError("chromium did not start")
        url = [t for t in tabs if t["type"] == "page"][0]["webSocketDebuggerUrl"]
        self.ws = await websockets.connect(url, max_size=None)

    async def cmd(self, method, **params):
        self.n += 1
        await self.ws.send(json.dumps({"id": self.n, "method": method, "params": params}))
        while True:
            m = json.loads(await self.ws.recv())
            if m.get("id") == self.n:
                if "error" in m:
                    raise RuntimeError(f"{method}: {m['error']}")
                return m.get("result", {})

    async def js(self, expr):
        return (await self.cmd("Runtime.evaluate", expression=expr, returnByValue=True, awaitPromise=True))["result"].get("value")

    async def shot(self):
        return base64.b64decode((await self.cmd("Page.captureScreenshot", format="png"))["data"])

    async def close(self):
        await self.ws.close()
        self.p.terminate()
        self.p.wait()
        shutil.rmtree(self.prof, ignore_errors=True)


async def phone_screens(c, lang):
    await c.cmd("Emulation.setUserAgentOverride", userAgent="Mozilla/5.0 (Linux; Android 14) Mobile", acceptLanguage=lang)
    await c.cmd("Emulation.setDeviceMetricsOverride", width=PHONE_W, height=PHONE_H, deviceScaleFactor=2, mobile=True)
    await c.cmd("Page.navigate", url="file://" + PAGE)
    await asyncio.sleep(1.5)
    # the demo says "Demo" and shows a note; for the picture the page looks connected (nothing in the page changes)
    await c.js("setConn('ok')")
    top = await c.shot()
    await c.js("document.querySelector('#scenes .scene:nth-child(3)').click()")   # load a scene: it gets the frame
    await asyncio.sleep(0.8)
    await c.js("scrollTo(0, document.body.scrollHeight)")
    await asyncio.sleep(0.6)
    return top, await c.shot()


async def compose(c, top, bottom, path):
    img = lambda b: "data:image/png;base64," + base64.b64encode(b).decode()
    style = "width:390px;border-radius:34px;box-shadow:0 0 0 7px #2c2d33,0 20px 60px rgba(0,0,0,.6)"
    html = ('<!DOCTYPE html><html><body style="margin:0;background:radial-gradient(circle at 50% 30%,#2b2340,#121318 70%);'
            'display:flex;gap:56px;justify-content:center;align-items:center;width:980px;height:900px">'
            f'<img src="{img(top)}" style="{style}"><img src="{img(bottom)}" style="{style}"></body></html>')
    await c.cmd("Emulation.setDeviceMetricsOverride", width=980, height=900, deviceScaleFactor=1.5, mobile=False)
    await c.cmd("Page.navigate", url="data:text/html;base64," + base64.b64encode(html.encode()).decode())
    await asyncio.sleep(0.8)
    with open(path, "wb") as f:
        f.write(await c.shot())
    print("wrote", os.path.relpath(path, ROOT))


async def main():
    os.makedirs(OUT, exist_ok=True)
    c = Chrome()
    try:
        await c.start()
        await c.cmd("Page.enable")
        for lang in ("de", "en"):
            top, bottom = await phone_screens(c, lang)
            await compose(c, top, bottom, os.path.join(OUT, f"screenshot-{lang}.png"))
    finally:
        await c.close()


if __name__ == "__main__":
    asyncio.run(main())
