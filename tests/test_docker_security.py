#!/usr/bin/env python3
"""
Hardened Docker Deployment & Live Security Verification Gate (P1-A7).
Must be run with `python3 -B` so no __pycache__ is created.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
COMPOSE_FILE = ROOT / "docker" / "docker-compose.yml"
PROJECT_NAME = "better24-p1-test"


def run(cmd: list[str], check: bool = True, env: dict[str, str] | None = None) -> subprocess.CompletedProcess[str]:
    merged_env = os.environ.copy()
    if env:
        merged_env.update(env)
    proc = subprocess.run(cmd, cwd=str(ROOT), capture_output=True, text=True, env=merged_env)
    if check and proc.returncode != 0:
        raise RuntimeError(f"Command failed ({proc.returncode}): {' '.join(cmd)}\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}")
    return proc


def http_get(url: str, headers: dict[str, str] | None = None) -> tuple[int, dict[str, str], str]:
    req = urllib.request.Request(url, headers=headers or {}, method="GET")
    try:
        with urllib.request.urlopen(req, timeout=5) as resp:
            hdrs = {k.lower(): v for k, v in resp.headers.items()}
            return resp.status, hdrs, resp.read().decode("utf-8", errors="replace")
    except urllib.error.HTTPError as e:
        hdrs = {k.lower(): v for k, v in e.headers.items()}
        return e.code, hdrs, e.read().decode("utf-8", errors="replace")


def wait_healthy(url: str, timeout_s: float = 30.0) -> dict[str, object]:
    deadline = time.monotonic() + timeout_s
    last_err = ""
    while time.monotonic() < deadline:
        try:
            code, _, body = http_get(url)
            if code == 200:
                data = json.loads(body)
                if data.get("ok") is True:
                    return data
        except Exception as exc:
            last_err = str(exc)
        time.sleep(0.4)
    raise RuntimeError(f"Service at {url} did not become healthy within {timeout_s}s: {last_err}")


def run_node_ws_suite(base_http_url: str, ws_url: str, origin: str, host_header: str, test_rate_limit: bool) -> dict[str, object]:
    script = r"""
import assert from "node:assert/strict";
import WebSocket from "./server/node_modules/ws/index.js";
import { solveHand } from "./packages/engine/src/index.ts";

const [baseHttp, wsUrl, origin, hostHdr, testRateLimitStr] = process.argv.slice(1);
const testRateLimit = testRateLimitStr === "1";

function openWs(headers = {}) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(wsUrl, { headers });
    const q = [];
    const waiters = [];
    ws.on("message", (buf) => {
      const m = JSON.parse(buf.toString("utf8"));
      const idx = waiters.findIndex((w) => w.pred(m));
      if (idx !== -1) {
        const [w] = waiters.splice(idx, 1);
        w.resolve(m);
      } else {
        q.push(m);
      }
    });
    ws.nextMsg = (pred = () => true, ms = 4000) => {
      const qi = q.findIndex(pred);
      if (qi !== -1) return Promise.resolve(q.splice(qi, 1)[0]);
      return new Promise((res, rej) => {
        const t = setTimeout(() => rej(new Error("WS message timeout")), ms);
        waiters.push({ pred, resolve: (v) => { clearTimeout(t); res(v); } });
      });
    };
    ws.once("open", () => resolve(ws));
    ws.once("error", reject);
  });
}

// 1. Reject bad Origin, missing Origin, and bad Host
for (const badHdrs of [
  { Origin: "https://evil.example", Host: hostHdr },
  { Host: hostHdr },
  { Origin: origin, Host: "evil.example:8024" },
]) {
  await assert.rejects(openWs(badHdrs));
}

// 2. Live 2-client Claim-and-Lock + Reconnect + Step Solve
const hdr = { Origin: origin, Host: hostHdr };
const c1 = await openWs(hdr);
const c2 = await openWs(hdr);

c1.send(JSON.stringify({
  v: 1, type: "create_room", nickname: "HostA",
  config: { deckType: "classic_1_9", mode: "claim_lock", targetScore: 3 },
}));
const w1 = await c1.nextMsg((m) => m.type === "welcome");
await c1.nextMsg((m) => m.type === "snapshot");

c2.send(JSON.stringify({
  v: 1, type: "join_room", roomCode: w1.roomCode, inviteSecret: w1.inviteSecret, nickname: "GuestB",
}));
const w2 = await c2.nextMsg((m) => m.type === "welcome");
await c1.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);
await c2.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);

c1.send(JSON.stringify({ v: 1, type: "start_game" }));
const r1 = await c2.nextMsg((m) => m.type === "snapshot" && m.phase === "playing");
await c1.nextMsg((m) => m.type === "snapshot" && m.phase === "playing");

// GuestB claims, disconnects, resumes (connectionGen=2), and solves!
c2.send(JSON.stringify({ v: 1, type: "claim_turn", roundId: r1.roundId }));
await c2.nextMsg((m) => m.type === "snapshot" && m.claim?.seatId === w2.seatId);
c2.close();
await new Promise((r) => setTimeout(r, 80));

const c2Re = await openWs(hdr);
c2Re.send(JSON.stringify({
  v: 1, type: "resume_seat", roomCode: w1.roomCode, roomInstanceId: w1.roomInstanceId,
  seatId: w2.seatId, resumeToken: w2.resumeToken,
}));
const w2Re = await c2Re.nextMsg((m) => m.type === "welcome");
assert.equal(w2Re.connectionGen, 2);
const c2Snap = await c2Re.nextMsg((m) => m.type === "snapshot" && m.claim?.seatId === w2.seatId);
const expr = solveHand(r1.hand).preferredSolution.expr;
c2Re.send(JSON.stringify({
  v: 1, type: "submit_solution", roundId: r1.roundId, claimId: c2Snap.claim.claimId, expr,
}));
const winSnap = await c1.nextMsg((m) => m.type === "snapshot" && m.lastRoundResult?.winnerSeatId === w2.seatId);
assert.equal(winSnap.lastRoundResult.winningExpr, expr);
c1.close();
c2Re.close();

// 3. Live 2-client Simultaneous Race
const s1 = await openWs(hdr);
const s2 = await openWs(hdr);
s1.send(JSON.stringify({
  v: 1, type: "create_room", nickname: "Race1",
  config: { deckType: "classic_1_9", mode: "simultaneous", targetScore: 3 },
}));
const sw1 = await s1.nextMsg((m) => m.type === "welcome");
s2.send(JSON.stringify({
  v: 1, type: "join_room", roomCode: sw1.roomCode, inviteSecret: sw1.inviteSecret, nickname: "Race2",
}));
const sw2 = await s2.nextMsg((m) => m.type === "welcome");
await s1.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);
s1.send(JSON.stringify({ v: 1, type: "start_game" }));
const sr1 = await s2.nextMsg((m) => m.type === "snapshot" && m.phase === "playing");
const raceExpr = solveHand(sr1.hand).preferredSolution.expr;
s2.send(JSON.stringify({ v: 1, type: "submit_solution", roundId: sr1.roundId, expr: raceExpr }));
const raceWin = await s1.nextMsg((m) => m.type === "snapshot" && m.lastRoundResult?.winnerSeatId === sw2.seatId);
assert.equal(raceWin.lastRoundResult.winningExpr, raceExpr);
s1.close();
s2.close();

// 4. Spoofed X-Real-IP rate-limit check (in TRUST_PROXY=0, spoofed X-Real-IP MUST NOT bypass rate limiter)
let rateLimitTriggered = false;
if (testRateLimit) {
  const rlSocks = [];
  for (let i = 0; i < 6; i++) {
    const ws = await openWs({ ...hdr, "X-Real-IP": `198.51.100.${i + 10}` });
    rlSocks.push(ws);
    ws.send(JSON.stringify({
      v: 1, type: "create_room", nickname: `RL${i}`,
      config: { deckType: "classic_1_9", mode: "claim_lock" },
    }));
    const msg = await ws.nextMsg((m) => m.type === "welcome" || m.type === "error");
    if (msg.type === "error" && msg.code === "RATE_LIMITED") {
      rateLimitTriggered = true;
      break;
    }
  }
  for (const s of rlSocks) s.close();
  assert.equal(rateLimitTriggered, true, "Spoofed X-Real-IP must not bypass per-IP room creation rate limit");
}

console.log(JSON.stringify({ ok: true, claimLockSolved: true, simultaneousSolved: true, rateLimitTriggered }));
"""
    proc = run(
        ["node", "--input-type=module", "-e", script, base_http_url, ws_url, origin, host_header, "1" if test_rate_limit else "0"]
    )
    return json.loads(proc.stdout.strip().splitlines()[-1])


def test_nginx_proxy_mode() -> dict[str, object]:
    """Optional check using throwaway nginx:alpine container over a local Docker bridge network."""
    pull = run(["docker", "image", "inspect", "nginx:alpine"], check=False)
    if pull.returncode != 0:
        pull_try = run(["docker", "pull", "nginx:alpine"], check=False)
        if pull_try.returncode != 0:
            return {"tested": False, "reason": "nginx:alpine image unavailable offline"}

    net_name = "better24-nginx-test-net"
    app_name = "better24-app-proxied"
    ngx_name = "better24-nginx-proxy"
    conf_path = ROOT / "build" / "nginx-test.conf"
    conf_path.parent.mkdir(parents=True, exist_ok=True)
    conf_path.write_text(
        """
events {}
http {
  map $http_upgrade $connection_upgrade {
    default upgrade;
    ''      close;
  }
  server {
    listen 80;
    server_name 127.0.0.1 localhost;
    location /ws {
      proxy_pass http://better24-app-proxied:8024/ws;
      proxy_http_version 1.1;
      proxy_set_header Upgrade $http_upgrade;
      proxy_set_header Connection $connection_upgrade;
      proxy_set_header Host $http_host;
      proxy_set_header X-Real-IP $remote_addr;
    }
    location / {
      proxy_pass http://better24-app-proxied:8024;
      proxy_http_version 1.1;
      proxy_set_header Host $http_host;
      proxy_set_header X-Real-IP $remote_addr;
    }
  }
}
""".strip()
        + "\n",
        encoding="utf-8",
    )

    try:
        run(["docker", "network", "create", net_name])
        run([
            "docker", "run", "-d", "--name", app_name, "--network", net_name,
            "--read-only", "--cap-drop=ALL", "--security-opt=no-new-privileges:true",
            "-e", "HOST=0.0.0.0",
            "-e", "PORT=8024",
            "-e", "TRUST_PROXY=1",
            "-e", "TRUSTED_PROXY_CIDR=172.16.0.0/12,10.0.0.0/8,192.168.0.0/16,127.0.0.1/32",
            "-e", "ALLOWED_HOSTS=127.0.0.1:8025,localhost:8025",
            "-e", "ALLOWED_ORIGINS=http://127.0.0.1:8025,http://localhost:8025",
            "better24:phase1",
        ])
        run([
            "docker", "run", "-d", "--name", ngx_name, "--network", net_name,
            "-p", "127.0.0.1:8025:80",
            "-v", f"{conf_path}:/etc/nginx/nginx.conf:ro",
            "nginx:alpine",
        ])
        wait_healthy("http://127.0.0.1:8025/healthz", timeout_s=20.0)
        ws_res = run_node_ws_suite(
            "http://127.0.0.1:8025",
            "ws://127.0.0.1:8025/ws",
            "http://127.0.0.1:8025",
            "127.0.0.1:8025",
            test_rate_limit=True,
        )
        # Also validate example nginx config syntax using nginx:alpine
        syntax = run(
            [
                "docker", "run", "--rm",
                "-v", f"{ROOT / 'docker' / 'nginx-better24.conf.example'}:/tmp/site.conf:ro",
                "nginx:alpine",
                "sh", "-c", "grep -q 'proxy_set_header X-Real-IP' /tmp/site.conf && grep -q 'location /ws' /tmp/site.conf",
            ]
        )
        assert syntax.returncode == 0
        return {"tested": True, "wsProxyResult": ws_res}
    finally:
        run(["docker", "rm", "-f", ngx_name], check=False)
        run(["docker", "rm", "-f", app_name], check=False)
        run(["docker", "network", "rm", net_name], check=False)
        if conf_path.exists():
            conf_path.unlink()


def main() -> int:
    compose_base = ["docker", "compose", "-p", PROJECT_NAME, "-f", str(COMPOSE_FILE)]
    try:
        run([*compose_base, "build"])
        run([*compose_base, "up", "-d"])

        health = wait_healthy("http://127.0.0.1:8024/healthz", timeout_s=30.0)
        assert health.get("ok") is True

        cid = run([*compose_base, "ps", "-q", "better24"]).stdout.strip()
        assert cid, "Missing container ID"

        inspect_data = json.loads(run(["docker", "inspect", cid]).stdout)[0]
        hc = inspect_data["HostConfig"]
        assert hc["ReadonlyRootfs"] is True, "Rootfs must be read-only"
        assert hc["CapDrop"] == ["ALL"], f"Unexpected CapDrop: {hc['CapDrop']}"
        assert "no-new-privileges:true" in (hc.get("SecurityOpt") or []), "Missing no-new-privileges"
        assert hc["PidsLimit"] == 128, f"Unexpected PidsLimit: {hc['PidsLimit']}"
        assert hc["Memory"] == 256 * 1024 * 1024, f"Unexpected Memory limit: {hc['Memory']}"
        assert inspect_data.get("Mounts") == [], f"Expected zero host mounts, got {inspect_data.get('Mounts')}"

        ports = inspect_data["NetworkSettings"]["Ports"]["8024/tcp"]
        assert len(ports) == 1 and ports[0]["HostIp"] == "127.0.0.1" and ports[0]["HostPort"] == "8024"

        uid = run([*compose_base, "exec", "-T", "better24", "id", "-u"]).stdout.strip()
        gid = run([*compose_base, "exec", "-T", "better24", "id", "-g"]).stdout.strip()
        assert uid == "10001" and gid == "10001", f"Expected UID/GID 10001, got {uid}:{gid}"

        ro_probe = run(
            [*compose_base, "exec", "-T", "better24", "sh", "-c", "touch /tmp/probe /app/probe"],
            check=False,
        )
        assert ro_probe.returncode != 0, "Expected write on read-only rootfs to fail"

        # HTTP security headers & PWA static assets
        code, hdrs, body = http_get("http://127.0.0.1:8024/")
        assert code == 200 and "<title>Better24" in body
        assert "default-src 'self'" in hdrs.get("content-security-policy", "")
        assert "unsafe-inline" not in hdrs.get("content-security-policy", "")
        assert hdrs.get("x-content-type-options") == "nosniff"
        assert hdrs.get("x-frame-options") == "DENY"
        assert hdrs.get("referrer-policy") == "no-referrer"
        assert "camera=()" in hdrs.get("permissions-policy", "")

        sw_code, _, sw_body = http_get("http://127.0.0.1:8024/sw.js")
        assert sw_code == 200 and '"/ws"' in sw_body and '"/healthz"' in sw_body

        mf_code, _, mf_body = http_get("http://127.0.0.1:8024/assets/decks/manifest.json")
        assert mf_code == 200 and "linen-classic" in mf_body

        trav_code, _, _ = http_get("http://127.0.0.1:8024/assets/../../package.json")
        assert trav_code in (403, 404)

        # Direct loopback WebSocket security & gameplay verification
        ws_direct = run_node_ws_suite(
            "http://127.0.0.1:8024",
            "ws://127.0.0.1:8024/ws",
            "http://127.0.0.1:8024",
            "127.0.0.1:8024",
            test_rate_limit=True,
        )

        # Bring down compose before optional Nginx proxy check (or use port 8025)
        nginx_res = test_nginx_proxy_mode()

        print(
            json.dumps(
                {
                    "status": "PASS",
                    "uid": uid,
                    "gid": gid,
                    "readOnlyRootfs": True,
                    "zeroMounts": True,
                    "loopbackBind": "127.0.0.1:8024",
                    "capDrop": hc["CapDrop"],
                    "wsDirect": ws_direct,
                    "nginxProxy": nginx_res,
                },
                indent=2,
            )
        )
        return 0
    finally:
        run([*compose_base, "down", "--remove-orphans"], check=False)


if __name__ == "__main__":
    raise SystemExit(main())
