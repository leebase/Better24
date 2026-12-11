import { describe, it } from "node:test";
import assert from "node:assert/strict";
import http from "node:http";
import path from "node:path";
import { fileURLToPath } from "node:url";
import WebSocket from "ws";
import { solveHand } from "../../packages/engine/src/index.ts";
import { createBetter24Server } from "../src/server.ts";
import {
  BoundedTokenBucketLimiter,
  ipMatchesCidrs,
  normalizeIp,
  parseCidrList,
  resolveClientIp,
} from "../src/security.ts";
import { verifyRoundProof } from "../src/proof.ts";

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..");
const WEB_DIST_DIR = path.join(REPO_ROOT, "web", "dist");

function findStepsForHand(hand) {
  const analysis = solveHand(hand);
  assert.ok(analysis.solvable && analysis.preferredSolution);
  return { expr: analysis.preferredSolution.expr, analysis };
}

class TestWsClient {
  constructor(url, headers = {}) {
    this.ws = new WebSocket(url, { headers });
    this.queue = [];
    this.waiters = [];
    this.closed = new Promise((resolve) => {
      this.ws.on("close", (code, reason) => resolve({ code, reason: reason.toString("utf8") }));
    });
    this.ws.on("message", (buf) => {
      const msg = JSON.parse(buf.toString("utf8"));
      if (this.waiters.length > 0) {
        const idx = this.waiters.findIndex((w) => w.pred(msg));
        if (idx !== -1) {
          const [waiter] = this.waiters.splice(idx, 1);
          waiter.resolve(msg);
          return;
        }
      }
      this.queue.push(msg);
    });
  }

  async open() {
    if (this.ws.readyState === WebSocket.OPEN) return;
    await new Promise((resolve, reject) => {
      this.ws.once("open", resolve);
      this.ws.once("error", reject);
    });
  }

  send(obj) {
    this.ws.send(JSON.stringify(obj));
  }

  async nextMsg(pred = () => true, timeoutMs = 3000) {
    const qIdx = this.queue.findIndex(pred);
    if (qIdx !== -1) {
      return this.queue.splice(qIdx, 1)[0];
    }
    return new Promise((resolve, reject) => {
      const t = setTimeout(() => {
        const i = this.waiters.indexOf(entry);
        if (i !== -1) this.waiters.splice(i, 1);
        reject(new Error(`Timed out waiting for WS message (${timeoutMs}ms)`));
      }, timeoutMs);
      const entry = {
        pred,
        resolve: (m) => {
          clearTimeout(t);
          resolve(m);
        },
      };
      this.waiters.push(entry);
    });
  }

  close() {
    try {
      this.ws.close();
    } catch {
      // Ignore.
    }
  }
}

async function httpGet(url, headers = {}) {
  return new Promise((resolve, reject) => {
    const req = http.get(url, { headers }, (res) => {
      const chunks = [];
      res.on("data", (c) => chunks.push(c));
      res.on("end", () => {
        resolve({
          status: res.statusCode ?? 0,
          headers: res.headers,
          body: Buffer.concat(chunks).toString("utf8"),
        });
      });
    });
    req.on("error", reject);
  });
}

describe("Security Helpers & Proxy Trust Boundary P1-A6", () => {
  it("normalizes IPv4-mapped IPv6 and enforces TRUST_PROXY=0 vs TRUST_PROXY=1 CIDR", () => {
    assert.equal(normalizeIp("::ffff:127.0.0.1"), "127.0.0.1");
    assert.equal(normalizeIp("::ffff:192.168.8.10"), "192.168.8.10");

    const cidrs = parseCidrList("127.0.0.1/32, 172.16.0.0/12");
    assert.equal(ipMatchesCidrs("127.0.0.1", cidrs), true);
    assert.equal(ipMatchesCidrs("172.18.0.5", cidrs), true);
    assert.equal(ipMatchesCidrs("203.0.113.5", cidrs), false);

    const fakeReq = (remoteAddress, xRealIp) => ({
      socket: { remoteAddress },
      headers: xRealIp ? { "x-real-ip": xRealIp } : {},
    });

    // TRUST_PROXY=0 strictly ignores X-Real-IP
    assert.equal(
      resolveClientIp(fakeReq("::ffff:127.0.0.1", "198.51.100.42"), {
        trustProxy: false,
        trustedProxyCidrs: cidrs,
        allowedHosts: null,
        allowedOrigins: null,
        cspConnectSrc: "'self'",
      }),
      "127.0.0.1",
    );

    // TRUST_PROXY=1 accepts X-Real-IP ONLY from trusted CIDR
    assert.equal(
      resolveClientIp(fakeReq("::ffff:172.18.0.2", "198.51.100.42"), {
        trustProxy: true,
        trustedProxyCidrs: cidrs,
        allowedHosts: null,
        allowedOrigins: null,
        cspConnectSrc: "'self'",
      }),
      "198.51.100.42",
    );

    // TRUST_PROXY=1 rejects spoofed X-Real-IP from untrusted source IP
    assert.equal(
      resolveClientIp(fakeReq("203.0.113.99", "1.2.3.4"), {
        trustProxy: true,
        trustedProxyCidrs: cidrs,
        allowedHosts: null,
        allowedOrigins: null,
        cspConnectSrc: "'self'",
      }),
      "203.0.113.99",
    );
  });

  it("bounds LRU rate-limiter table size at maxEntries", () => {
    const limiter = new BoundedTokenBucketLimiter({
      maxEntries: 10_000,
      capacity: 5,
      refillPerSec: 1,
    });
    const now = process.hrtime.bigint();
    for (let i = 0; i < 10_500; i++) {
      limiter.consume(`10.0.${(i >> 8) & 255}.${i & 255}`, now);
    }
    assert.equal(limiter.size(), 10_000);
  });

  it("verifies P1-A5 proof combinations including step+expr canonical match/mismatch", () => {
    const okSteps = verifyRoundProof({
      hand: [3, 3, 8, 8],
      reducerState: null,
      rawSteps: [
        { leftTileId: 2, op: "div", rightTileId: 0 },
        { leftTileId: 1, op: "sub", rightTileId: 4 },
        { leftTileId: 3, op: "div", rightTileId: 5 },
      ],
      rawExpr: "8 / (3 - 8 / 3)",
    });
    assert.equal(okSteps.ok, true);

    const mismatch = verifyRoundProof({
      hand: [1, 2, 3, 4],
      reducerState: null,
      rawSteps: [
        { leftTileId: 0, op: "add", rightTileId: 1 }, // 3
        { leftTileId: 4, op: "add", rightTileId: 2 }, // 6
        { leftTileId: 5, op: "mul", rightTileId: 3 }, // 24
      ],
      rawExpr: "1 * 2 * 3 * 4",
    });
    assert.equal(mismatch.ok, false);
    assert.equal(mismatch.error, "PROOF_MISMATCH");
  });
});

describe("Hardened WebSocket Multiplayer Server P1-A3..P1-A6", () => {
  it("serves security headers, /healthz, rejects path traversal, and rejects bad WS Origins/Hosts", async () => {
    const srv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      webDistDir: WEB_DIST_DIR,
    });
    const { port } = await srv.start();
    try {
      const health = await httpGet(`http://127.0.0.1:${port}/healthz`);
      assert.equal(health.status, 200);
      assert.equal(JSON.parse(health.body).ok, true);
      assert.ok(health.headers["content-security-policy"]?.includes("default-src 'self'"));
      assert.equal(health.headers["x-content-type-options"], "nosniff");
      assert.equal(health.headers["x-frame-options"], "DENY");
      assert.equal(health.headers["referrer-policy"], "no-referrer");

      const trav = await httpGet(`http://127.0.0.1:${port}/assets/../../package.json`);
      assert.ok(trav.status === 403 || trav.status === 404);

      // Bad Origin rejected before WS upgrade
      await assert.rejects(async () => {
        const badOrigin = new TestWsClient(`ws://127.0.0.1:${port}/ws`, {
          Origin: "https://evil.example",
        });
        await badOrigin.open();
      });

      // Missing Origin rejected before WS upgrade
      await assert.rejects(async () => {
        const noOrigin = new TestWsClient(`ws://127.0.0.1:${port}/ws`);
        await noOrigin.open();
      });
    } finally {
      await srv.close();
    }
  });

  it("handles Claim-and-Lock, reconnect grace without extending clock, forfeit, host promotion, and cmdId dedup", async () => {
    const srv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      roomTuning: {
        defaultShotClockMs: 2500,
        defaultReconnectGraceMs: 1200,
        defaultRoundIdleMs: 20_000,
        defaultRoundRevealMs: 100,
      },
    });
    const { port } = await srv.start();
    const wsUrl = `ws://127.0.0.1:${port}/ws`;
    const hdr = { Origin: `http://127.0.0.1:${port}` };

    const c1 = new TestWsClient(wsUrl, hdr);
    const c2 = new TestWsClient(wsUrl, hdr);
    try {
      await c1.open();
      c1.send({
        v: 1,
        type: "create_room",
        cmdId: "create-1",
        nickname: "Alice",
        config: { deckType: "classic_1_9", mode: "claim_lock", targetScore: 3 },
      });
      const w1 = await c1.nextMsg((m) => m.type === "welcome");
      const s1 = await c1.nextMsg((m) => m.type === "snapshot");
      assert.equal(w1.connectionGen, 1);
      assert.ok(w1.inviteSecret && w1.resumeToken);
      assert.equal(s1.hostSeatId, w1.seatId);

      // Wrong invite secret rejected
      await c2.open();
      c2.send({
        v: 1,
        type: "join_room",
        roomCode: w1.roomCode,
        inviteSecret: "wrong-secret",
        nickname: "Bob",
      });
      const joinErr = await c2.nextMsg((m) => m.type === "error");
      assert.equal(joinErr.code, "INVALID_ROOM_OR_SECRET");

      // Correct invite secret joins cleanly
      c2.send({
        v: 1,
        type: "join_room",
        roomCode: w1.roomCode,
        inviteSecret: w1.inviteSecret,
        nickname: "Bob",
      });
      const w2 = await c2.nextMsg((m) => m.type === "welcome");
      await c1.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);
      await c2.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);

      // Start match (host)
      c1.send({ v: 1, type: "start_game", cmdId: "start-1" });
      // Duplicate cmdId returns ack without re-starting!
      c1.send({ v: 1, type: "start_game", cmdId: "start-1" });
      const ack = await c1.nextMsg((m) => m.type === "ack");
      assert.equal(ack.duplicate, true);
      const r1Snap = await c1.nextMsg((m) => m.type === "snapshot" && m.phase === "playing");
      await c2.nextMsg((m) => m.type === "snapshot" && m.phase === "playing");

      // Privacy check: no seed, no future hands, no solution exposed in active snapshot!
      assert.equal(r1Snap.seed, undefined);
      assert.equal(r1Snap.solutions, undefined);
      assert.equal(r1Snap.preferredSolution, undefined);

      // Bob claims first; Alice's competing claim fails cleanly
      c2.send({ v: 1, type: "claim_turn", roundId: r1Snap.roundId });
      const claimSnap2 = await c2.nextMsg((m) => m.type === "snapshot" && m.claim?.seatId === w2.seatId);
      await c1.nextMsg((m) => m.type === "snapshot" && m.claim?.seatId === w2.seatId);

      c1.send({ v: 1, type: "claim_turn", roundId: r1Snap.roundId });
      const errClaim = await c1.nextMsg((m) => m.type === "error");
      assert.equal(errClaim.code, "ALREADY_CLAIMED");

      // Bob disconnects mid-claim, resumes with resumeToken -> connectionGen=2, claim preserved without extending clock!
      const claimBeforeDisc = claimSnap2.claim.remainingMs;
      c2.close();
      await c2.closed;
      await c1.nextMsg((m) => m.type === "snapshot" && m.seats.some((s) => s.seatId === w2.seatId && !s.connected));

      const c2Re = new TestWsClient(wsUrl, hdr);
      await c2Re.open();
      c2Re.send({
        v: 1,
        type: "resume_seat",
        roomCode: w1.roomCode,
        roomInstanceId: w1.roomInstanceId,
        seatId: w2.seatId,
        resumeToken: w2.resumeToken,
      });
      const w2Re = await c2Re.nextMsg((m) => m.type === "welcome");
      assert.equal(w2Re.connectionGen, 2);
      const snapAfterResume = await c2Re.nextMsg((m) => m.type === "snapshot" && m.claim?.seatId === w2.seatId);
      assert.ok(snapAfterResume.claim.remainingMs <= claimBeforeDisc);

      // Bob submits WRONG expression -> forfeits once and locks out
      const [ha, hb, hc, hd] = r1Snap.hand;
      const wrongExpr = ha + hb + hc + hd === 24 ? `${ha} - ${hb} - ${hc} - ${hd}` : `${ha} + ${hb} + ${hc} + ${hd}`;
      c2Re.send({
        v: 1,
        type: "submit_solution",
        roundId: r1Snap.roundId,
        claimId: snapAfterResume.claim.claimId,
        expr: wrongExpr,
      });
      const wrongErr = await c2Re.nextMsg((m) => m.type === "error");
      assert.equal(wrongErr.code, "NOT_24");
      await c2Re.nextMsg((m) => m.type === "snapshot" && m.forfeitedSeatIds.includes(w2.seatId));

      // Alice leaves while host -> Bob promoted to host!
      c1.send({ v: 1, type: "leave_room" });
      await c1.closed;
      const promotedSnap = await c2Re.nextMsg((m) => m.type === "snapshot" && m.hostSeatId === w2.seatId);
      assert.equal(promotedSnap.hostSeatId, w2.seatId);
      c2Re.close();
    } finally {
      c1.close();
      c2.close();
      await srv.close();
    }
  });

  it("handles Simultaneous Race private reducers, first-win, and idle-room eviction ignoring pings", async () => {
    const srv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      roomTuning: {
        idleRoomTimeoutMs: 200,
        defaultRoundRevealMs: 100,
      },
    });
    const { port } = await srv.start();
    const wsUrl = `ws://127.0.0.1:${port}/ws`;
    const hdr = { Origin: `http://127.0.0.1:${port}` };
    const c1 = new TestWsClient(wsUrl, hdr);
    const c2 = new TestWsClient(wsUrl, hdr);
    try {
      await c1.open();
      await c2.open();
      c1.send({
        v: 1,
        type: "create_room",
        nickname: "Host",
        config: { deckType: "classic_1_9", mode: "simultaneous", targetScore: 3 },
      });
      const w1 = await c1.nextMsg((m) => m.type === "welcome");
      await c1.nextMsg((m) => m.type === "snapshot");

      c2.send({
        v: 1,
        type: "join_room",
        roomCode: w1.roomCode,
        inviteSecret: w1.inviteSecret,
        nickname: "Challenger",
      });
      const w2 = await c2.nextMsg((m) => m.type === "welcome");
      await c2.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);

      c1.send({ v: 1, type: "start_game" });
      const playSnap = await c2.nextMsg((m) => m.type === "snapshot" && m.phase === "playing");
      assert.equal(playSnap.myReducer.revision, 0);

      // Challenger solves via valid expression
      const { expr } = findStepsForHand(playSnap.hand);
      c2.send({ v: 1, type: "submit_solution", roundId: playSnap.roundId, expr });
      const winSnap = await c1.nextMsg((m) => m.type === "snapshot" && m.lastRoundResult?.winnerSeatId === w2.seatId);
      assert.equal(winSnap.lastRoundResult.winningExpr, expr);

      // Wait for round 2, then send pings only -> idle room must still evict after 200ms!
      await c1.nextMsg((m) => m.type === "snapshot" && m.phase === "playing" && m.roundNumber === 2);
      const pingTimer = setInterval(() => {
        if (c1.ws.readyState === WebSocket.OPEN) {
          c1.send({ v: 1, type: "ping" });
        }
      }, 40);
      const closedEv = await c1.closed;
      clearInterval(pingTimer);
      assert.equal(closedEv.code, 4008);
    } finally {
      c1.close();
      c2.close();
      await srv.close();
    }
  });

  it("enforces pre-join timeout, maxRooms, rate limits, and maxPayload", async () => {
    const srv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      preJoinTimeoutMs: 150,
      roomCreateCapacity: 2,
      roomCreateRefillPerSec: 0.01,
      roomTuning: { maxRooms: 2 },
    });
    const { port } = await srv.start();
    const wsUrl = `ws://127.0.0.1:${port}/ws`;
    const hdr = { Origin: `http://127.0.0.1:${port}` };

    const idleSock = new TestWsClient(wsUrl, hdr);
    let c1;
    try {
      await idleSock.open();
      const kicked = await idleSock.closed;
      assert.equal(kicked.code, 4002);

      // Oversized payload (> 4096 bytes) closes socket
      const bigSock = new TestWsClient(wsUrl, hdr);
      await bigSock.open();
      bigSock.ws.send("x".repeat(5000));
      const bigClose = await bigSock.closed;
      assert.equal(bigClose.code, 1009);

      // Room creation rate limit kicks in after 2 rooms
      c1 = new TestWsClient(wsUrl, hdr);
      await c1.open();
      c1.send({
        v: 1,
        type: "create_room",
        nickname: "A",
        config: { deckType: "classic_1_9", mode: "claim_lock" },
      });
      await c1.nextMsg((m) => m.type === "welcome");

      const c2 = new TestWsClient(wsUrl, hdr);
      const c3 = new TestWsClient(wsUrl, hdr);
      await c2.open();
      c2.send({
        v: 1,
        type: "create_room",
        nickname: "B",
        config: { deckType: "classic_1_9", mode: "claim_lock" },
      });
      await c2.nextMsg((m) => m.type === "welcome");

      await c3.open();
      c3.send({
        v: 1,
        type: "create_room",
        nickname: "C",
        config: { deckType: "classic_1_9", mode: "claim_lock" },
      });
      const rateErr = await c3.nextMsg((m) => m.type === "error");
      assert.equal(rateErr.code, "RATE_LIMITED");
      c2.close();
      c3.close();
    } finally {
      idleSock.close();
      c1?.close();
      await srv.close();
    }
  });

  it("enforces disconnect grace expiry, all-forfeit reveal/advance, and authentic no-solution privacy", async () => {
    const srv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      roomTuning: {
        defaultShotClockMs: 2500,
        defaultReconnectGraceMs: 120,
        defaultRoundIdleMs: 15_000,
        defaultRoundRevealMs: 80,
      },
    });
    const { port } = await srv.start();
    const wsUrl = `ws://127.0.0.1:${port}/ws`;
    const hdr = { Origin: `http://127.0.0.1:${port}` };

    const c1 = new TestWsClient(wsUrl, hdr);
    const c2 = new TestWsClient(wsUrl, hdr);
    try {
      await c1.open();
      await c2.open();
      c1.send({
        v: 1,
        type: "create_room",
        nickname: "Host",
        config: {
          deckType: "playing_cards_ak",
          mode: "claim_lock",
          guaranteedSolvable: false,
          targetScore: 5,
        },
      });
      const w1 = await c1.nextMsg((m) => m.type === "welcome");
      await c1.nextMsg((m) => m.type === "snapshot");

      c2.send({
        v: 1,
        type: "join_room",
        roomCode: w1.roomCode,
        inviteSecret: w1.inviteSecret,
        nickname: "P2",
      });
      const w2 = await c2.nextMsg((m) => m.type === "welcome");
      await c2.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);

      c1.send({ v: 1, type: "start_game" });
      const snap1 = await c1.nextMsg((m) => m.type === "snapshot" && m.phase === "playing");
      await c2.nextMsg((m) => m.type === "snapshot" && m.phase === "playing");

      // Privacy check: difficultyDots MUST be null during active authentic round
      assert.equal(snap1.difficultyDots, null);

      // P2 claims and disconnects -> grace expires in 120ms -> P2 forfeited automatically!
      c2.send({ v: 1, type: "claim_turn", roundId: snap1.roundId });
      await c2.nextMsg((m) => m.type === "snapshot" && m.claim?.seatId === w2.seatId);
      c2.close();
      await c2.closed;

      const afterGrace = await c1.nextMsg(
        (m) => m.type === "snapshot" && m.forfeitedSeatIds.includes(w2.seatId) && m.claim === null,
      );
      assert.equal(afterGrace.claim, null);

      // Host claims and submits wrong expression -> all active seats forfeited -> reveal & advance to round 2
      c1.send({ v: 1, type: "claim_turn", roundId: snap1.roundId });
      const hostClaim = await c1.nextMsg((m) => m.type === "snapshot" && m.claim?.seatId === w1.seatId);
      c1.send({
        v: 1,
        type: "submit_solution",
        roundId: snap1.roundId,
        claimId: hostClaim.claim.claimId,
        expr: "999 + 1 + 1 + 1",
      });
      await c1.nextMsg((m) => m.type === "error");
      const r2 = await c1.nextMsg((m) => m.type === "snapshot" && m.phase === "playing" && m.roundNumber === 2);
      assert.equal(r2.roundNumber, 2);
      assert.ok(["all_forfeited", "timeout", "solved"].includes(r2.lastRoundResult?.outcome));
    } finally {
      c1.close();
      c2.close();
      await srv.close();
    }
  });
});
