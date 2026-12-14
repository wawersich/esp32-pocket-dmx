#!/usr/bin/env python3
"""Checks of the web page's two languages, in headless Chromium (demo mode, no node needed).

    python3 tools/page_test.py

- German and English text tables have the same keys and placeholders; no English text is German.
- "Automatic" picks the language from the browser list; a stored choice wins; a bad stored value is ignored.
- With English, no German word is left anywhere on the page (also settings, messages, undo bar).
- Switching at run time keeps the loaded scene, the spot and the tab; written messages follow.
- The self-test sentence for every result the node can send, in both languages.
Needs `chromium` and the Python package `websockets` (see readme_screenshots.py).
"""
import asyncio
import json
import os
import re
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from readme_screenshots import PAGE, Chrome  # noqa: E402

HOOK = ("window.T={L,t,get lang(){return lang},stText,errText,toast,fwCheck,apply,S,whiteFix,dmxFrame,get calSpot(){return calSpot},get curScene(){return curScene},"
        "get sel(){return sel},get tab(){return tab}};\n")
START = "applyLang();\nrenderAll();\nconnect();"
GERMAN = re.compile(r"[äöüÄÖÜß]|\b(der|die|das|und|nicht|mit|aus|Szene|Szenen|Farbe|Helligkeit|Gesamt|Speichern|"
                    r"Einstellungen|Lampe|Kanäle|Rückgängig|Weiß|Suchen|Verbinde|Verbunden|Getrennt|Passwort|Neu|"
                    r"Gerät|Laufzeit|kurz|stark|mittel|schwach|Abbrechen|Fertig|Hochladen|Startadresse|Paketlänge|"
                    r"Selbsttest|Heimnetz)\b")
TEXTS = """(() => { const out = [];
  const w = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  while (w.nextNode()) { const n = w.currentNode;
    if (n.textContent.trim() && !n.parentElement.closest('script,style,#lang')) out.push(n.textContent.trim()); }
  document.querySelectorAll('[aria-label],[title],[placeholder],[aria-description]').forEach(e =>
    ['aria-label', 'title', 'placeholder', 'aria-description'].forEach(a => e.hasAttribute(a) && out.push(e.getAttribute(a))));
  return out; })()"""
SELFTEST = [  # what the node sends, and the start of the English and German sentence
    ({"result": "ok", "ok": True, "break_us": 176, "mab_us": 16, "interval_us": 10050, "frames": 7, "mismatches": 0},
     "DMX signal OK: BREAK 176 µs, MAB 16 µs, interval 10.0 ms, 7 of 7", "DMX-Signal in Ordnung: BREAK 176 µs, MAB 16 µs, Abstand 10,0 ms, 7 von 7"),
    ({"result": "bad", "ok": False, "break_us": 176, "mab_us": 16, "interval_us": 24300, "frames": 5, "mismatches": 2},
     "DMX signal faulty: BREAK 176 µs, MAB 16 µs, interval 24.3 ms, 5 of 7", "DMX-Signal fehlerhaft: BREAK 176 µs, MAB 16 µs, Abstand 24,3 ms, 5 von 7"),
    ({"result": "gap", "ok": False, "min_gap_us": 900, "min_gap_limit_us": 1204},
     "DMX signal faulty: two frames came too close together (900 µs, at least 1204 µs", "DMX-Signal fehlerhaft: Zwei Pakete kamen zu dicht hintereinander (900 µs, erlaubt sind mindestens 1204 µs"),
    ({"result": "no_signal", "ok": False}, "No DMX signal", "Kein DMX-Signal"),
    ({"result": "not_run", "ok": False, "msg": "Self-test could not run (ESP_ERR_NO_MEM)."},
     "Self-test could not run (ESP_ERR_NO_MEM).", "Selbsttest konnte nicht laufen (ESP_ERR_NO_MEM)."),
    ({"result": "not_run", "ok": False, "code": "selftest_unavailable", "msg": "x"}, "Self-test not available.", "Selbsttest nicht verfügbar."),
]
fails = []


def check(name, ok, info=""):
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f"  {info}"))
    if not ok:
        fails.append(name)


async def page(c, url, accept, stored=None):
    await c.cmd("Emulation.setUserAgentOverride", userAgent="Mozilla/5.0 (Linux; Android 14) Mobile", acceptLanguage=accept)
    await c.cmd("Page.navigate", url=url)
    await asyncio.sleep(1.0)
    await c.js("localStorage.clear()" if stored is None else f"localStorage.clear(); localStorage.setItem('pdmx-lang', {stored!r})")
    await c.cmd("Page.reload")
    await asyncio.sleep(1.2)


async def main():
    tmp = tempfile.mkdtemp(prefix="pdmx-page-")
    src = open(PAGE, encoding="utf-8").read()
    assert src.count(START) == 1, "start of the page script not found"
    with open(os.path.join(tmp, "index.html"), "w", encoding="utf-8") as f:
        f.write(src.replace(START, HOOK + START))
    url = "file://" + os.path.join(tmp, "index.html")
    c = Chrome()
    try:
        await c.start()
        await c.cmd("Page.enable")
        await c.cmd("Emulation.setDeviceMetricsOverride", width=390, height=844, deviceScaleFactor=1, mobile=True)

        await page(c, url, "de-DE")
        bad = await c.js("""(() => { const d = T.L.de, e = T.L.en, bad = [];
          const ph = s => JSON.stringify(String(s).match(/\\{\\d\\}/g) || []);
          new Set([...Object.keys(d), ...Object.keys(e)]).forEach(k => {
            if (!(k in d) || !(k in e)) return bad.push('missing ' + k);
            if (Array.isArray(d[k])) { if (d[k].length !== e[k].length || e[k].some(x => !x)) bad.push('list ' + k); return; }
            if (!d[k] || !e[k]) bad.push('empty ' + k);
            if (ph(d[k]) !== ph(e[k])) bad.push('placeholders ' + k); });
          return bad; })()""")
        check("tables: same keys, lists and placeholders", bad == [], bad)
        en = await c.js("Object.values(T.L.en).flat()")
        check("tables: no German in English texts", not [x for x in en if GERMAN.search(x)], [x for x in en if GERMAN.search(x)])

        for accept, stored, want in [("de-DE", None, "de"), ("de-AT,en", None, "de"), ("en-US", None, "en"), ("fr-FR", None, "en"),
                                     ("fr-FR,de", None, "de"), ("de-DE", "en", "en"), ("en-US", "de", "de"), ("en-US", "xx", "en")]:
            await page(c, url, accept, stored)
            got = await c.js("[T.lang, document.documentElement.lang]")
            check(f"language: browser {accept}, stored {stored} -> {want}", got == [want, want], got)

        # English page with sheets, messages and undo bar in use
        await page(c, url, "en-US")
        await c.js("document.querySelector('#scenes .scene:nth-child(2)').click()")
        await c.js("T.toast(() => T.errText({code: 'invalid', msg: 'Invalid spot.'}))")
        await c.js("document.getElementById('scsave').click(); document.getElementById('scname').value = 'Zz';"
                   "document.getElementById('saveok').click()")
        await c.js("document.getElementById('gear').click(); document.getElementById('stest').click(); document.getElementById('wscan').click()")
        await asyncio.sleep(0.4)
        left = sorted({x for x in await c.js(TEXTS) if GERMAN.search(x)})
        check("English page: no German word left", not left, left)
        for sel, want in [("#undotext", "“Zz” saved"), ("#toast", "Invalid message to the node (Invalid spot)."), ("#conn span", "Demo")]:
            got = await c.js(f"document.querySelector('{sel}').textContent")
            check(f"English {sel}", got == want, got)
        for r, en_text, _ in SELFTEST:
            got = await c.js(f"T.stText({json.dumps(r)})")
            check(f"English self-test {r['result']}{' ' + r['code'] if 'code' in r else ''}", got.startswith(en_text), got)

        # firmware file check before uploading (same rules as the node)
        fw = os.path.join(os.path.dirname(PAGE), "..", "..", "build", "esp32-pocket-dmx.bin")
        if os.path.exists(fw):
            head = list(open(fw, "rb").read(180))
            for name, data, fname, want in [("own firmware", head, "x.bin", True), ("JPEG", [0xFF, 0xD8, 0xFF] + head[3:], "x.bin", False),
                                             ("other project", head[:80] + list(b"other".ljust(32, b"\0")), "x.bin", False),
                                             ("not .bin", head, "x.jpg", False)]:
                got = await c.js(f"T.fwCheck(new File([new Uint8Array({json.dumps(data)}), new Uint8Array(4096)], {json.dumps(fname)}))", )
                check(f"file check: {name} -> {want}", bool(got) is want and (not got or got["build"] == bytes(open(fw, "rb").read(180)[176:180]).hex()), got)
        else:
            print("   (no build/esp32-pocket-dmx.bin: file check skipped)")

        # white balance: the same examples as the firmware's test (test_white_balance), spot by spot
        await c.js("T.S.info.white[1] = [218, 255, 169]")
        for rgb, want in [([255, 255, 255], [218, 255, 169]), ([255, 0, 0], [255, 0, 0]), ([255, 180, 180], [229, 180, 119]),
                          ([0, 255, 255], [0, 255, 255]), ([100, 255, 255], [85, 255, 221]), ([10, 20, 30], [9, 20, 27]), ([0, 0, 0], [0, 0, 0])]:
            got = await c.js(f"T.whiteFix({json.dumps(rgb + [40])}, 1)")
            check(f"white balance {rgb}", got == want + [40], got)
        check("white balance only for its spot", await c.js("T.whiteFix([255, 255, 255, 0], 0)") == [255, 255, 255, 0])
        check("no checkbox for the white LEDs any more", await c.js("!document.getElementById('auto')"))
        vis = await c.js("(document.querySelector('#tabs button[data-t=kreis]').click(), [!document.getElementById('vrow').hidden, !document.getElementById('wrow').hidden])")
        check("colour strength and white sliders visible", vis == [True, True], vis)
        tab = await c.js("""(document.querySelector('#tabs button[data-t=weiss]').click(),
            [document.getElementById('wrow').hidden, document.getElementById('vrow').hidden])""")
        check("white tab: own mix slider instead of colour and white sliders", tab == [True, True], tab)
        for pos, want in [(50, [255, 255, 255, 255]), (0, [255, 255, 255, 0]), (100, [0, 0, 0, 255]), (25, [255, 255, 255, 128]), (75, [128, 128, 128, 255])]:
            got = await c.js(f"""(document.getElementById('ct').value = 50, document.getElementById('ct').dispatchEvent(new Event('input')),
                document.getElementById('wmix').value = {pos}, document.getElementById('wmix').dispatchEvent(new Event('input')), T.S.spots[T.sel === 'all' ? 0 : T.sel])""")
            check(f"white tab: mix {pos} -> {want}", got == want, got)
        warm = await c.js("""(document.getElementById('ct').value = 0, document.getElementById('ct').dispatchEvent(new Event('input')), T.S.spots[T.sel === 'all' ? 0 : T.sel])""")
        check("white tab: warm tone only from RGB, scaled by the mix (75: RGB half, W full)", warm == [128, 75, 25, 255], warm)
        await c.js("document.querySelector('#tabs button[data-t=kreis]').click()")
        # dialog: spot 3, change red, compare (the node shows it), save only that spot
        await c.js("""document.getElementById('gear').click();
            document.querySelector('#calspots button[data-s="2"]').click();
            const r = document.getElementById('calR'); r.value = 100; r.dispatchEvent(new Event('input'));
            document.getElementById('calshow').click()""")
        cmp = await c.js("[T.calSpot, T.dmxFrame()]")
        check("comparison: spot 3 shows the mix, others white LEDs", cmp[0] == 2 and cmp[1][0] == 255 and cmp[1][4] == 255 and cmp[1][9] == 100
              and cmp[1][12] == 0 and cmp[1][16] == 255 and cmp[1][17] == 0, cmp)
        saved = await c.js("""document.getElementById('calsave').click();
            [T.S.info.white[2], T.S.info.white_level[2], T.S.info.white[0], T.S.info.white_level[0]]""")
        check("save: spot 3 at full scale with its level, spot 1 unchanged", saved == [[100, 255, 255], 255, [255, 255, 255], 255], saved)
        off = await c.js("(document.getElementById('calshow').click(), T.dmxFrame()[0] === T.S.master)")
        check("comparison off: the light is back", off is True, off)
        await c.js("T.S.info.white = [[255,255,255],[255,255,255],[255,255,255],[255,255,255]]; document.getElementById('setx').click()")

        # after an update: the page tells whether the new firmware runs or the node went back
        for name, build, uptime, trial, want, kept in [
                ("still the old firmware", "aaaa0000", 9999, False, "", True),
                ("new firmware on trial", "bbbb1111", 3, True, "The new firmware has started and is still being checked …", True),
                ("new firmware confirmed", "bbbb1111", 40, False, "Update done: version 9.9 is running now.", False),
                ("node went back", "aaaa0000", 3, False, "The new firmware did not start. The previous one is running again.", False)]:
            got = await c.js(f"""(sessionStorage.setItem('pdmx-ota', JSON.stringify({{want: 'bbbb1111', at: Date.now() - 60000}})),
                document.getElementById('fwmsg').textContent = '',
                T.apply({{type: 'info', info: Object.assign((({{trial, ...rest}}) => rest)(T.S.info), {{build: '{build}', version: '9.9', uptime: {uptime}}},
                                                            {'{trial: true}' if trial else '{}'})}}),
                [document.getElementById('fwmsg').textContent, sessionStorage.getItem('pdmx-ota') !== null])""")
            check(f"after update: {name}", got == [want, kept], got)
        await c.js("sessionStorage.removeItem('pdmx-ota'); T.toast(() => T.errText({code: 'invalid', msg: 'Invalid spot.'}))")

        # switch to German while running
        before = await c.js("[T.curScene, T.sel, T.tab, document.querySelectorAll('#scenes .scene.cur').length]")
        await c.js("const l = document.getElementById('lang'); l.value = 'de'; l.dispatchEvent(new Event('change'))")
        await asyncio.sleep(0.2)
        check("switch keeps scene, spot, tab and frame", await c.js("[T.curScene, T.sel, T.tab, document.querySelectorAll('#scenes .scene.cur').length]") == before)
        for sel, want in [("#undotext", "„Zz“ gespeichert"), ("#toast", "Ungültige Nachricht an den Node (Invalid spot)."),
                          ("#stmsg", "Demo: Der Node würde jetzt sein eigenes DMX-Signal nachmessen."), ("#scsave", "Als neue Szene speichern")]:
            got = await c.js(f"document.querySelector('{sel}').textContent")
            check(f"German after switch {sel}", got == want, got)
        check("choice stored on the phone", await c.js("localStorage.getItem('pdmx-lang')") == "de")
        for r, _, de_text in SELFTEST:
            got = await c.js(f"T.stText({json.dumps(r)})")
            check(f"German self-test {r['result']}{' ' + r['code'] if 'code' in r else ''}", got.startswith(de_text), got)
    finally:
        await c.close()
        shutil.rmtree(tmp, ignore_errors=True)
    print(f"\n{'all passed' if not fails else f'{len(fails)} failed'}")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    asyncio.run(main())
