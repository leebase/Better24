import { describe, it } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import http from "node:http";
import net from "node:net";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import WebSocket from "ws";
import { solveHand } from "../../packages/engine/src/index.ts";
import { DEFAULT_ROOM_TUNING, RoomManager } from "../src/room.ts";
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

  it("B1: bounds room.seats under >= 100 join/leave cycles and does not reset idle eviction on churn", async () => {
    const maxSeatsPerRoom = 8;
    const srv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      msgBurstCapacity: 500,
      msgBurstRefillPerSec: 500,
      roomTuning: { maxSeatsPerRoom },
    });
    const { port } = await srv.start();
    const wsUrl = `ws://127.0.0.1:${port}/ws`;
    const hdr = { Origin: `http://127.0.0.1:${port}` };
    const host = new TestWsClient(wsUrl, hdr);
    try {
      await host.open();
      host.send({
        v: 1,
        type: "create_room",
        nickname: "Host",
        config: { deckType: "classic_1_9", mode: "claim_lock" },
      });
      const wHost = await host.nextMsg((m) => m.type === "welcome");
      await host.nextMsg((m) => m.type === "snapshot");

      const room = srv.roomManager.getRoom(wHost.roomCode);
      assert.ok(room);
      const initialProgressNs = room.getLastProgressNs();

      for (let i = 0; i < 110; i++) {
        const guest = new TestWsClient(wsUrl, hdr);
        await guest.open();
        guest.send({
          v: 1,
          type: "join_room",
          roomCode: wHost.roomCode,
          inviteSecret: wHost.inviteSecret,
          nickname: `G${i}`,
        });
        await guest.nextMsg((m) => m.type === "welcome");
        const joinSnap = await guest.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);
        assert.equal(joinSnap.seats.length, 2);
        await host.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);

        assert.ok(room.seats.size <= 2 * maxSeatsPerRoom, `Seat table grew to ${room.seats.size}`);

        guest.send({ v: 1, type: "leave_room" });
        await guest.closed;
        const afterLeaveSnap = await host.nextMsg((m) => m.type === "snapshot" && m.seats.length === 1);
        assert.equal(afterLeaveSnap.seats.length, 1);
        assert.equal(room.seats.size, 1);
        assert.ok(room.seats.size <= 2 * maxSeatsPerRoom);
      }

      // Join/leave churn must NOT reset idle-room eviction timestamp
      assert.equal(room.getLastProgressNs(), initialProgressNs);
    } finally {
      host.close();
      await srv.close();
    }

    // Also verify idle eviction still triggers on schedule despite active join/leave churn
    const idleSrv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      roomTuning: { idleRoomTimeoutMs: 200 },
    });
    const { port: idlePort } = await idleSrv.start();
    const idleWsUrl = `ws://127.0.0.1:${idlePort}/ws`;
    const idleHdr = { Origin: `http://127.0.0.1:${idlePort}` };
    const idleHost = new TestWsClient(idleWsUrl, idleHdr);
    try {
      await idleHost.open();
      idleHost.send({
        v: 1,
        type: "create_room",
        nickname: "IdleHost",
        config: { deckType: "classic_1_9", mode: "claim_lock" },
      });
      const wIdle = await idleHost.nextMsg((m) => m.type === "welcome");
      await idleHost.nextMsg((m) => m.type === "snapshot");

      const churnInterval = setInterval(async () => {
        if (idleHost.ws.readyState !== WebSocket.OPEN) return;
        const g = new TestWsClient(idleWsUrl, idleHdr);
        try {
          await g.open();
          g.send({
            v: 1,
            type: "join_room",
            roomCode: wIdle.roomCode,
            inviteSecret: wIdle.inviteSecret,
            nickname: "Churner",
          });
          await g.nextMsg((m) => m.type === "welcome" || m.type === "error", 500);
          g.send({ v: 1, type: "leave_room" });
        } catch {
          // Room may have closed mid-churn.
        } finally {
          g.close();
        }
      }, 40);

      const evicted = await idleHost.closed;
      clearInterval(churnInterval);
      assert.equal(evicted.code, 4008);
    } finally {
      idleHost.close();
      await idleSrv.close();
    }
  });

  it("B2: promotes resumed/joined seat to host after host disconnects while nobody else is connected", async () => {
    const srv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      roomTuning: {
        defaultReconnectGraceMs: 120,
        defaultRoundIdleMs: 10_000,
      },
    });
    const { port } = await srv.start();
    const wsUrl = `ws://127.0.0.1:${port}/ws`;
    const hdr = { Origin: `http://127.0.0.1:${port}` };

    const a = new TestWsClient(wsUrl, hdr);
    const b = new TestWsClient(wsUrl, hdr);
    let bResumed;
    let cJoined;
    try {
      // A hosts
      await a.open();
      a.send({
        v: 1,
        type: "create_room",
        nickname: "Alice",
        config: { deckType: "classic_1_9", mode: "claim_lock", targetScore: 3 },
      });
      const wA = await a.nextMsg((m) => m.type === "welcome");
      await a.nextMsg((m) => m.type === "snapshot" && m.hostSeatId === wA.seatId);

      // B joins
      await b.open();
      b.send({
        v: 1,
        type: "join_room",
        roomCode: wA.roomCode,
        inviteSecret: wA.inviteSecret,
        nickname: "Bob",
      });
      const wB = await b.nextMsg((m) => m.type === "welcome");
      await a.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);
      await b.nextMsg((m) => m.type === "snapshot" && m.seats.length === 2);

      // B disconnects
      b.close();
      await b.closed;
      await a.nextMsg((m) => m.type === "snapshot" && m.seats.some((s) => s.seatId === wB.seatId && !s.connected));

      // A disconnects while nobody else is connected!
      a.close();
      await a.closed;

      // B resumes immediately (within grace) and waits past the grace period
      bResumed = new TestWsClient(wsUrl, hdr);
      await bResumed.open();
      bResumed.send({
        v: 1,
        type: "resume_seat",
        roomCode: wA.roomCode,
        roomInstanceId: wA.roomInstanceId,
        seatId: wB.seatId,
        resumeToken: wB.resumeToken,
      });
      await bResumed.nextMsg((m) => m.type === "welcome");

      // Wait past grace period -> B becomes host automatically!
      const promotedSnap = await bResumed.nextMsg(
        (m) => m.type === "snapshot" && m.hostSeatId === wB.seatId,
      );
      assert.equal(promotedSnap.hostSeatId, wB.seatId);

      // B can start the game as the new host!
      bResumed.send({ v: 1, type: "start_game" });
      const playSnap = await bResumed.nextMsg((m) => m.type === "snapshot" && m.phase === "playing");
      assert.equal(playSnap.hostSeatId, wB.seatId);

      // Also verify addSeat immediate promotion when host disconnects and someone joins AFTER grace
      bResumed.close();
      await bResumed.closed;
      await new Promise((r) => setTimeout(r, 160));

      cJoined = new TestWsClient(wsUrl, hdr);
      await cJoined.open();
      cJoined.send({
        v: 1,
        type: "join_room",
        roomCode: wA.roomCode,
        inviteSecret: wA.inviteSecret,
        nickname: "Charlie",
      });
      const wC = await cJoined.nextMsg((m) => m.type === "welcome");
      const snapC = await cJoined.nextMsg((m) => m.type === "snapshot");
      assert.equal(snapC.hostSeatId, wC.seatId);
    } finally {
      a.close();
      b.close();
      bResumed?.close();
      cJoined?.close();
      await srv.close();
    }
  });

  it("B3: prevents single-IP room exhaustion via per-IP cap and short empty-room eviction (fake clock + live WS)", async () => {
    // 1. Deterministic fake-clock test at maximum rate-limited cadence against default maxRooms=50
    const rm = new RoomManager();
    assert.equal(rm.tuning.maxRooms, 50);
    assert.equal(rm.tuning.maxActiveRoomsPerIp, 3);
    assert.equal(rm.tuning.emptyRoomIdleMs, 60_000);

    const limiter = new BoundedTokenBucketLimiter({
      maxEntries: 10_000,
      capacity: 5,
      refillPerSec: 1 / 12,
    });
    const attackerIp = "198.51.100.77";
    const honestIp = "203.0.113.88";
    const stepNs = 12_000_000_000n; // 12s steady-state refill cadence
    let nowNs = 1_000_000_000_000n;
    let tooManyErrors = 0;

    // Initial burst of 5 at t=0 + 200 steps at max 12s cadence (2400s total)
    for (let step = 0; step < 205; step++) {
      if (step >= 5) {
        nowNs += stepNs;
      }
      if (limiter.consume(attackerIp, nowNs, 1)) {
        const res = rm.createRoom({ deckType: "classic_1_9", mode: "claim_lock" }, nowNs, attackerIp);
        if (!res.ok) {
          assert.equal(res.code, "TOO_MANY_ROOMS");
          tooManyErrors += 1;
        } else {
          // Attacker immediately abandons room (connectedCount == 0, emptySinceNs == nowNs)
          assert.equal(res.room.getConnectedSeatCount(), 0);
        }
      }
      assert.ok(rm.rooms.size <= rm.tuning.maxActiveRoomsPerIp, `Expected <= 3 rooms, got ${rm.rooms.size}`);
      assert.ok(rm.rooms.size < rm.tuning.maxRooms);

      // Second IP can ALWAYS create (and clean up) a room!
      const secondIpRes = rm.createRoom({ deckType: "classic_1_9", mode: "claim_lock" }, nowNs, honestIp);
      assert.equal(secondIpRes.ok, true);
      if (secondIpRes.ok) {
        secondIpRes.room.destroy(1000, "test cleanup");
        rm.rooms.delete(secondIpRes.room.roomCode);
      }
    }
    assert.ok(tooManyErrors > 0);
    rm.destroyAll();

    // 2. Live WebSocket verification of TOO_MANY_ROOMS and prompt empty-room reclamation
    const srv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      roomCreateCapacity: 10,
      roomCreateRefillPerSec: 10,
      roomTuning: {
        maxActiveRoomsPerIp: 2,
        emptyRoomIdleMs: 120,
      },
    });
    const { port } = await srv.start();
    const wsUrl = `ws://127.0.0.1:${port}/ws`;
    const hdr = { Origin: `http://127.0.0.1:${port}` };
    const socks = [];
    try {
      for (let i = 0; i < 2; i++) {
        const c = new TestWsClient(wsUrl, hdr);
        socks.push(c);
        await c.open();
        c.send({ v: 1, type: "create_room", nickname: `R${i}`, config: { deckType: "classic_1_9", mode: "claim_lock" } });
        await c.nextMsg((m) => m.type === "welcome");
      }

      // 3rd concurrent room from same IP hits TOO_MANY_ROOMS
      const c3 = new TestWsClient(wsUrl, hdr);
      socks.push(c3);
      await c3.open();
      c3.send({ v: 1, type: "create_room", nickname: "R2", config: { deckType: "classic_1_9", mode: "claim_lock" } });
      const err = await c3.nextMsg((m) => m.type === "error");
      assert.equal(err.code, "TOO_MANY_ROOMS");

      // Disconnect the first two sockets so those rooms become empty, wait past emptyRoomIdleMs (120ms)
      socks[0].close();
      socks[1].close();
      await socks[0].closed;
      await socks[1].closed;
      await new Promise((r) => setTimeout(r, 180));

      // Now creating a room from the same IP succeeds after abandoned-room eviction!
      c3.send({ v: 1, type: "create_room", nickname: "R3", config: { deckType: "classic_1_9", mode: "claim_lock" } });
      const w3 = await c3.nextMsg((m) => m.type === "welcome");
      assert.ok(w3.roomCode);
    } finally {
      for (const s of socks) s.close();
      await srv.close();
    }
  });

  it("enforces WS heartbeat ping/pong, terminates half-open sockets, strips bidi/zero-width nicknames, and handles stream errors", async () => {
    const tempDist = fs.mkdtempSync(path.join(os.tmpdir(), "b24-dist-"));
    const unreadableFile = path.join(tempDist, "secret.txt");
    fs.writeFileSync(path.join(tempDist, "index.html"), "<html><body>ok</body></html>", "utf8");
    fs.writeFileSync(unreadableFile, "unreadable", "utf8");
    fs.chmodSync(unreadableFile, 0o000);

    const srv = createBetter24Server({
      host: "127.0.0.1",
      port: 0,
      webDistDir: tempDist,
      heartbeatIntervalMs: 50,
      roomTuning: {
        idleRoomTimeoutMs: 240,
      },
    });
    const { port } = await srv.start();
    const wsUrl = `ws://127.0.0.1:${port}/ws`;
    const hdr = { Origin: `http://127.0.0.1:${port}` };

    const cAlive = new TestWsClient(wsUrl, hdr);
    try {
      // 1. Stream error on unreadable file returns 500 without crashing server
      if (process.getuid?.() !== 0) {
        const errResp = await httpGet(`http://127.0.0.1:${port}/secret.txt`);
        assert.equal(errResp.status, 500);
        const health = await httpGet(`http://127.0.0.1:${port}/healthz`);
        assert.equal(health.status, 200);
      }

      // 2. Bidi / zero-width stripping in nickname sanitizer
      await cAlive.open();
      cAlive.send({
        v: 1,
        type: "create_room",
        nickname: "\u202E\u200B\uFEFF\u2066",
        config: { deckType: "classic_1_9", mode: "claim_lock" },
      });
      const badNick = await cAlive.nextMsg((m) => m.type === "error");
      assert.equal(badNick.code, "INVALID_NICKNAME");

      cAlive.send({
        v: 1,
        type: "create_room",
        nickname: "\u202EAl\u200Bice\uFEFF\u2069\u200E",
        config: { deckType: "classic_1_9", mode: "claim_lock" },
      });
      await cAlive.nextMsg((m) => m.type === "welcome");
      const snap = await cAlive.nextMsg((m) => m.type === "snapshot");
      assert.equal(snap.seats[0].nickname, "Alice");

      // 3. Unresponsive half-open raw socket (never answers WS ping frames) is terminated by heartbeat
      let pingCount = 0;
      cAlive.ws.on("ping", () => {
        pingCount += 1;
      });

      const rawClosed = await new Promise((resolve, reject) => {
        const sock = net.connect(port, "127.0.0.1", () => {
          sock.write(
            `GET /ws HTTP/1.1\r\n` +
              `Host: 127.0.0.1:${port}\r\n` +
              `Origin: http://127.0.0.1:${port}\r\n` +
              `Upgrade: websocket\r\n` +
              `Connection: Upgrade\r\n` +
              `Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n` +
              `Sec-WebSocket-Version: 13\r\n\r\n`,
          );
        });
        let upgraded = false;
        sock.on("data", (chunk) => {
          if (!upgraded && chunk.toString("utf8").includes("101 Switching Protocols")) {
            upgraded = true;
          }
          // Intentionally ignore server ping frames and never send pong!
        });
        const timer = setTimeout(() => {
          sock.destroy();
          reject(new Error("Unresponsive WS socket was not terminated by heartbeat"));
        }, 2000);
        sock.on("close", () => {
          clearTimeout(timer);
          resolve(upgraded);
        });
        sock.on("error", () => {
          // Ignore reset on server terminate.
        });
      });
      assert.equal(rawClosed, true);

      // 4. Responsive cAlive answers pings, yet idle room STILL evicts at idleRoomTimeoutMs (4008)!
      const closedEv = await cAlive.closed;
      assert.equal(closedEv.code, 4008);
      assert.ok(pingCount >= 1, `Expected >= 1 server ping frame, got ${pingCount}`);
    } finally {
      cAlive.close();
      await srv.close();
      try {
        fs.chmodSync(unreadableFile, 0o644);
      } catch {
        // Ignore cleanup chmod errors.
      }
      fs.rmSync(tempDist, { recursive: true, force: true });
    }
  });
});
