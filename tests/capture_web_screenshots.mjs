#!/usr/bin/env node
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { createBetter24Server } from "../server/src/server.ts";

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const WEB_DIST_DIR = path.join(REPO_ROOT, "web", "dist");
const OUT_DIR = path.join(REPO_ROOT, "build", "smoke-web");
const CHROME_BIN = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome";

class CdpClient {
  constructor(wsUrl) {
    this.ws = new WebSocket(wsUrl);
    this.seq = 1;
    this.pending = new Map();
    this.events = [];
    this.ws.addEventListener("message", (ev) => {
      const msg = JSON.parse(String(ev.data));
      if (msg.id !== undefined) {
        const p = this.pending.get(msg.id);
        if (p) {
          this.pending.delete(msg.id);
          if (msg.error) p.reject(new Error(JSON.stringify(msg.error)));
          else p.resolve(msg.result);
        }
      } else {
        this.events.push(msg);
      }
    });
  }

  async open() {
    if (this.ws.readyState === WebSocket.OPEN) return;
    await new Promise((resolve, reject) => {
      this.ws.addEventListener("open", resolve, { once: true });
      this.ws.addEventListener("error", reject, { once: true });
    });
  }

  send(method, params = {}) {
    const id = this.seq++;
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject });
      this.ws.send(JSON.stringify({ id, method, params }));
    });
  }

  async evalJs(expression) {
    const res = await this.send("Runtime.evaluate", {
      expression,
      awaitPromise: true,
      returnByValue: true,
    });
    if (res.exceptionDetails) {
      throw new Error(`Page JS error: ${JSON.stringify(res.exceptionDetails)}`);
    }
    return res.result?.value;
  }

  close() {
    try {
      this.ws.close();
    } catch {
      // Ignore.
    }
  }
}

async function launchChrome(userDataDir) {
  const proc = spawn(
    CHROME_BIN,
    [
      "--headless=new",
      "--remote-debugging-port=0",
      `--user-data-dir=${userDataDir}`,
      "--no-first-run",
      "--no-default-browser-check",
      "--disable-gpu",
      "--window-size=412,915",
      "about:blank",
    ],
    { stdio: ["ignore", "pipe", "pipe"] },
  );

  const wsUrl = await new Promise((resolve, reject) => {
    let buf = "";
    const timer = setTimeout(() => reject(new Error("Chrome DevTools startup timeout")), 15_000);
    proc.stderr.on("data", (chunk) => {
      buf += chunk.toString("utf8");
      const m = buf.match(/DevTools listening on (ws:\/\/[^\s]+)/);
      if (m) {
        clearTimeout(timer);
        resolve(m[1]);
      }
    });
    proc.once("exit", (code) => {
      clearTimeout(timer);
      reject(new Error(`Chrome exited early (${code}): ${buf}`));
    });
  });

  const u = new URL(wsUrl);
  const targetsResp = await fetch(`http://${u.host}/json/list`);
  const targets = await targetsResp.json();
  const pageTarget = targets.find((t) => t.type === "page") ?? targets[0];
  assert.ok(pageTarget?.webSocketDebuggerUrl, "Missing CDP page target");
  return { proc, pageWsUrl: pageTarget.webSocketDebuggerUrl };
}

async function main() {
  if (!fs.existsSync(CHROME_BIN)) {
    console.log(JSON.stringify({ status: "SKIPPED", reason: "Chrome binary not found" }));
    return;
  }
  fs.mkdirSync(OUT_DIR, { recursive: true });
  const srv = createBetter24Server({
    host: "127.0.0.1",
    port: 0,
    webDistDir: WEB_DIST_DIR,
  });
  const { port } = await srv.start();
  const baseUrl = `http://127.0.0.1:${port}`;
  const userDataDir = fs.mkdtempSync(path.join(os.tmpdir(), "b24-chrome-"));
  let chromeProc = null;
  let cdp = null;

  try {
    const launched = await launchChrome(userDataDir);
    chromeProc = launched.proc;
    cdp = new CdpClient(launched.pageWsUrl);
    await cdp.open();
    await cdp.send("Page.enable");
    await cdp.send("Runtime.enable");
    await cdp.send("Emulation.setDeviceMetricsOverride", {
      width: 412,
      height: 915,
      deviceScaleFactor: 2,
      mobile: true,
    });

    await cdp.send("Page.navigate", { url: baseUrl });
    await new Promise((r) => setTimeout(r, 700));

    // Verify no horizontal overflow on 412px mobile viewport & check composited contrast against face.jpg pixels!
    const checks = await cdp.evalJs(`(async () => {
      const overflow = document.documentElement.scrollWidth > document.documentElement.clientWidth;
      const manifest = await (await fetch('/assets/decks/manifest.json')).json();
      function hexRgb(h) {
        const x = h.replace('#', '');
        return [parseInt(x.slice(0,2),16), parseInt(x.slice(2,4),16), parseInt(x.slice(4,6),16)];
      }
      function relLum([r,g,b]) {
        const ch = (c) => { c /= 255; return c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055)/1.055, 2.4); };
        return 0.2126*ch(r) + 0.7152*ch(g) + 0.0722*ch(b);
      }
      function contrast(c1, c2) {
        const l1 = relLum(c1), l2 = relLum(c2);
        return (Math.max(l1,l2)+0.05)/(Math.min(l1,l2)+0.05);
      }
      const deckContrasts = [];
      for (const d of manifest.decks) {
        const img = new Image();
        img.src = '/assets/decks/' + d.faceImage;
        await img.decode();
        const canvas = document.createElement('canvas');
        canvas.width = 100; canvas.height = 100;
        const ctx = canvas.getContext('2d');
        ctx.drawImage(img, 0, 0, 100, 100);
        const avgRegion = (x, y, w, h) => {
          const px = ctx.getImageData(x, y, w, h).data;
          let rSum=0, gSum=0, bSum=0, n=px.length/4;
          for (let i=0; i<px.length; i+=4) { rSum+=px[i]; gSum+=px[i+1]; bSum+=px[i+2]; }
          return [Math.round(rSum/n), Math.round(gSum/n), Math.round(bSum/n)];
        };
        const cardBg = hexRgb(d.palette.cardBg);
        const blendOver = (bg, a) => [
          Math.round(cardBg[0]*a + bg[0]*(1-a)),
          Math.round(cardBg[1]*a + bg[1]*(1-a)),
          Math.round(cardBg[2]*a + bg[2]*(1-a)),
        ];
        // Sample the 4 actual numeral quadrant regions (top, right, bottom, left) + center pips
        const quadrantRects = [
          [34, 12, 32, 28], // q-top
          [60, 34, 28, 32], // q-right
          [34, 60, 32, 28], // q-bottom
          [12, 34, 28, 32], // q-left
        ];
        let minPrimary = Infinity;
        let minRed = Infinity;
        for (const [x, y, w, h] of quadrantRects) {
          const qFace = avgRegion(x, y, w, h);
          const qNumeralBg = blendOver(qFace, 0.78);
          minPrimary = Math.min(minPrimary, contrast(hexRgb(d.palette.inkPrimary), qNumeralBg));
          minRed = Math.min(minRed, contrast(hexRgb(d.palette.inkRedAccent), qNumeralBg));
        }
        const centerFace = avgRegion(36, 36, 28, 28);
        const pipBg = blendOver(centerFace, 0.88);
        deckContrasts.push({
          id: d.id,
          primaryVsFace: Number(minPrimary.toFixed(2)),
          redVsFace: Number(minRed.toFixed(2)),
          pipVsFace: Number(contrast(hexRgb(d.palette.pipColor), pipBg).toFixed(2)),
        });
      }
      return { overflow, title: document.title, deckContrasts };
    })()`);

    assert.equal(checks.overflow, false, "Mobile solo viewport has horizontal overflow");
    for (const dc of checks.deckContrasts) {
      assert.ok(dc.primaryVsFace >= 4.5, `${dc.id} primary contrast ${dc.primaryVsFace} < 4.5`);
      assert.ok(dc.redVsFace >= 4.5, `${dc.id} red contrast ${dc.redVsFace} < 4.5`);
      assert.ok(dc.pipVsFace >= 3.0, `${dc.id} pip contrast ${dc.pipVsFace} < 3.0`);
    }

    const shot = async (filename) => {
      const { data } = await cdp.send("Page.captureScreenshot", { format: "png" });
      fs.writeFileSync(path.join(OUT_DIR, filename), Buffer.from(data, "base64"));
    };

    // 1. Mobile Solo (Modern + Classic Linen)
    await shot("mobile_solo.png");

    // 2. Retro Tabletop + Retro 90's Desktop + Playing Cards A-K
    await cdp.evalJs(`(() => {
      document.querySelector('button[aria-label="Toggle surface theme"]').click();
      const deckSelect = document.querySelector('select[aria-label="Card Deck Mode"]');
      deckSelect.value = 'playing_cards_ak';
      deckSelect.dispatchEvent(new Event('change'));
    })()`);
    await new Promise((r) => setTimeout(r, 150));
    await cdp.evalJs(`(() => {
      for (const b of document.querySelectorAll('button')) {
        if (b.textContent === 'Decks') { b.click(); break; }
      }
      for (const b of document.querySelectorAll('.deck-card-option')) {
        if (b.textContent.includes("Retro 90")) { b.click(); break; }
      }
      for (const b of document.querySelectorAll('dialog button')) {
        if (b.textContent === 'Done') { b.click(); break; }
      }
    })()`);
    await new Promise((r) => setTimeout(r, 350));
    await shot("mobile_retro_teal.png");

    // 3. 4-Corner Tabletop Buzzer (back to Modern + Classic 1-9 for crisp contrast)
    await cdp.evalJs(`(() => {
      document.querySelector('button[data-mode="tabletop"]').click();
    })()`);
    await new Promise((r) => setTimeout(r, 300));
    await shot("tabletop_4corner.png");

    // 4. Real-Time Friends Room (create room + start round)
    await cdp.evalJs(`(() => {
      document.querySelector('button[data-mode="friends"]').click();
    })()`);
    await new Promise((r) => setTimeout(r, 200));
    await cdp.evalJs(`(() => {
      const nick = document.getElementById('friends-nickname');
      nick.value = 'Alice';
      nick.dispatchEvent(new Event('input'));
      for (const b of document.querySelectorAll('button[type="submit"]')) {
        if (b.textContent === 'Create Room') { b.click(); break; }
      }
    })()`);
    await new Promise((r) => setTimeout(r, 400));
    await cdp.evalJs(`(() => {
      for (const b of document.querySelectorAll('button')) {
        if (b.textContent === 'Start Match') { b.click(); break; }
      }
    })()`);
    await new Promise((r) => setTimeout(r, 400));
    await shot("friends_room.png");

    const consoleErrors = cdp.events.filter(
      (e) => e.method === "Runtime.exceptionThrown",
    );
    assert.equal(consoleErrors.length, 0, `Runtime exceptions: ${JSON.stringify(consoleErrors)}`);

    console.log(
      JSON.stringify(
        {
          status: "PASS",
          screenshots: [
            "build/smoke-web/mobile_solo.png",
            "build/smoke-web/mobile_retro_teal.png",
            "build/smoke-web/tabletop_4corner.png",
            "build/smoke-web/friends_room.png",
          ],
          deckContrasts: checks.deckContrasts,
        },
        null,
        2,
      ),
    );
  } finally {
    cdp?.close();
    if (chromeProc && !chromeProc.killed) {
      chromeProc.kill("SIGKILL");
    }
    fs.rmSync(userDataDir, { recursive: true, force: true });
    await srv.close();
  }
}

await main();
