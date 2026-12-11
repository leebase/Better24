import crypto from "node:crypto";
import type { WebSocket } from "ws";
import {
  type ClassicDealtHand,
  type ClassicSlot,
  type DeckType,
  type DifficultyDots,
  EngineError,
  type HandAnalysis,
  type PlayingCard,
  type PlayingCardDealtHand,
  type ReducerState,
  applyStep,
  createReducerState,
  dealClassicDeck,
  dealPlayingCardDeck,
  formatRationalDisplay,
  isValidOp,
  resetReducerState,
  undoStep,
} from "../../packages/engine/src/index.ts";
import { ensureClassicPrecomputed, solveHandCached, verifyRoundProof } from "./proof.ts";

export type RoomMode = "claim_lock" | "simultaneous";
export type RoomPhase = "lobby" | "playing" | "round_end" | "finished";

export interface RoomConfig {
  readonly deckType: DeckType;
  readonly mode: RoomMode;
  readonly targetScore: number;
  readonly guaranteedSolvable: boolean;
  readonly shotClockMs: number;
  readonly roundIdleMs: number;
  readonly reconnectGraceMs: number;
  readonly roundRevealMs: number;
}

export interface RoomTuning {
  readonly maxRooms: number;
  readonly maxActiveRoomsPerIp: number;
  readonly maxSeatsPerRoom: number;
  readonly maxOutboundBufferedBytes: number;
  readonly idleRoomTimeoutMs: number;
  readonly emptyRoomIdleMs: number;
  readonly resumeTokenTtlMs: number;
  readonly defaultShotClockMs: number;
  readonly defaultRoundIdleMs: number;
  readonly defaultReconnectGraceMs: number;
  readonly defaultRoundRevealMs: number;
}

export const DEFAULT_ROOM_TUNING: RoomTuning = {
  maxRooms: 50,
  maxActiveRoomsPerIp: 3,
  maxSeatsPerRoom: 8,
  maxOutboundBufferedBytes: 65_536,
  idleRoomTimeoutMs: 15 * 60 * 1000,
  emptyRoomIdleMs: 60_000,
  resumeTokenTtlMs: 24 * 60 * 60 * 1000,
  defaultShotClockMs: 15_000,
  defaultRoundIdleMs: 60_000,
  defaultReconnectGraceMs: 5_000,
  defaultRoundRevealMs: 3_500,
};

interface DealtRoundHand {
  readonly hand: readonly [number, number, number, number];
  readonly cards: readonly PlayingCard[] | null;
  readonly slots: readonly ClassicSlot[] | null;
  readonly analysis: HandAnalysis;
}

interface ActiveClaim {
  readonly claimId: number;
  readonly seatId: string;
  readonly claimDeadlineNs: bigint;
  graceDeadlineNs: bigint | null;
  reducer: ReducerState;
}

interface RoundResult {
  readonly roundId: number;
  readonly outcome: "solved" | "no_solution_claimed" | "all_forfeited" | "timeout";
  readonly winnerSeatId: string | null;
  readonly winningExpr: string | null;
  readonly sampleSolution: string | null;
  readonly solvable: boolean;
}

interface SeatState {
  readonly seatId: string;
  nickname: string;
  score: number;
  connected: boolean;
  left: boolean;
  connectionGen: number;
  ws: WebSocket | null;
  resumeToken: string;
  resumeExpiresAtMs: number;
  reducer: ReducerState | null;
  readonly cmdDedup: Map<string, { ok: boolean; error?: string; message?: string }>;
}

const ROOM_CODE_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

function msToNs(ms: number): bigint {
  return BigInt(Math.max(0, Math.round(ms))) * 1_000_000n;
}

function nsToRemainingMs(nowNs: bigint, deadlineNs: bigint): number {
  const diff = deadlineNs - nowNs;
  if (diff <= 0n) return 0;
  return Number((diff + 999_999n) / 1_000_000n);
}

function generateRoomCode(existing: ReadonlyMap<string, GameRoom>): string {
  for (let attempt = 0; attempt < 100; attempt++) {
    const bytes = crypto.randomBytes(6);
    let code = "";
    for (let i = 0; i < 6; i++) {
      code += ROOM_CODE_ALPHABET[bytes[i]! % ROOM_CODE_ALPHABET.length]!;
    }
    if (!existing.has(code)) return code;
  }
  throw new Error("Failed to allocate unique room code");
}

function generateToken(byteLen: number): string {
  return crypto.randomBytes(byteLen).toString("base64url");
}

function timingSafeEqualStr(a: string, b: string): boolean {
  const bufA = Buffer.from(a, "utf8");
  const bufB = Buffer.from(b, "utf8");
  if (bufA.length !== bufB.length) return false;
  return crypto.timingSafeEqual(bufA, bufB);
}

const NICKNAME_STRIP_RE =
  /[\u0000-\u001F\u007F\u0080-\u009F\u200B-\u200F\u202A-\u202E\u2066-\u2069\uFEFF]/g;

function sanitizeNickname(raw: unknown): string | null {
  if (typeof raw !== "string") return null;
  const cleaned = raw.replace(NICKNAME_STRIP_RE, "").trim();
  if (cleaned.length < 1 || cleaned.length > 24) return null;
  return cleaned;
}

function sendJsonSafe(ws: WebSocket | null, payload: unknown, maxBufferedBytes: number): void {
  if (!ws || ws.readyState !== 1 /* OPEN */) return;
  if (ws.bufferedAmount > maxBufferedBytes) {
    try {
      ws.terminate();
    } catch {
      // Ignore termination errors.
    }
    return;
  }
  try {
    ws.send(JSON.stringify(payload));
  } catch {
    try {
      ws.terminate();
    } catch {
      // Ignore termination errors.
    }
  }
}

export class GameRoom {
  readonly roomInstanceId: string;
  readonly roomCode: string;
  readonly creatorIp: string;
  private readonly inviteSecret: string;
  readonly config: RoomConfig;
  private readonly tuning: RoomTuning;
  private readonly onRoomEmptyOrEvicted: (roomCode: string) => void;

  private phase: RoomPhase = "lobby";
  private hostSeatId = "";
  private nextSeatSeq = 1;
  private readonly seats = new Map<string, SeatState>();

  private deckHands: DealtRoundHand[] = [];
  private deckCursor = 0;
  private roundId = 0;
  private roundNumber = 0;
  private currentHand: DealtRoundHand | null = null;
  private roundDeadlineNs: bigint | null = null;
  private revealDeadlineNs: bigint | null = null;
  private hostGraceDeadlineNs: bigint | null = null;
  private emptySinceNs: bigint | null;
  private nextClaimId = 1;
  private claim: ActiveClaim | null = null;
  private readonly forfeitedSeatIds = new Set<string>();
  private lastRoundResult: RoundResult | null = null;
  private lastProgressNs: bigint;
  private timerHandle: NodeJS.Timeout | null = null;
  private destroyed = false;

  constructor(params: {
    roomCode: string;
    creatorIp: string;
    config: RoomConfig;
    tuning: RoomTuning;
    nowNs: bigint;
    onRoomEmptyOrEvicted: (roomCode: string) => void;
  }) {
    this.roomInstanceId = crypto.randomUUID();
    this.roomCode = params.roomCode;
    this.creatorIp = params.creatorIp;
    this.inviteSecret = generateToken(16);
    this.config = params.config;
    this.tuning = params.tuning;
    this.lastProgressNs = params.nowNs;
    this.emptySinceNs = params.nowNs;
    this.onRoomEmptyOrEvicted = params.onRoomEmptyOrEvicted;
  }

  getLastProgressNs(): bigint {
    return this.lastProgressNs;
  }

  getEmptySinceNs(): bigint | null {
    return this.emptySinceNs;
  }

  getSeatTableSize(): number {
    return this.seats.size;
  }

  getActiveSeatCount(): number {
    let cnt = 0;
    for (const s of this.seats.values()) {
      if (!s.left) cnt++;
    }
    return cnt;
  }

  getConnectedSeatCount(): number {
    let cnt = 0;
    for (const s of this.seats.values()) {
      if (!s.left && s.connected) cnt++;
    }
    return cnt;
  }

  verifyInviteSecret(candidate: string): boolean {
    return timingSafeEqualStr(candidate, this.inviteSecret);
  }

  private markProgress(nowNs: bigint): void {
    this.lastProgressNs = nowNs;
  }

  private clearTimer(): void {
    if (this.timerHandle !== null) {
      clearTimeout(this.timerHandle);
      this.timerHandle = null;
    }
  }

  destroy(closeCode = 4008, closeReason = "Room closed"): void {
    if (this.destroyed) return;
    this.destroyed = true;
    this.clearTimer();
    for (const seat of this.seats.values()) {
      if (seat.ws) {
        try {
          seat.ws.close(closeCode, closeReason);
        } catch {
          try {
            seat.ws.terminate();
          } catch {
            // Ignore.
          }
        }
        seat.ws = null;
      }
      seat.connected = false;
    }
  }

  private scheduleNextDeadline(nowNs: bigint): void {
    this.clearTimer();
    if (this.destroyed) return;

    let earliestNs: bigint | null = null;
    const consider = (d: bigint | null): void => {
      if (d === null) return;
      if (earliestNs === null || d < earliestNs) {
        earliestNs = d;
      }
    };

    if (this.phase === "playing") {
      consider(this.roundDeadlineNs);
      if (this.claim) {
        consider(this.claim.claimDeadlineNs);
        consider(this.claim.graceDeadlineNs);
      }
    } else if (this.phase === "round_end") {
      consider(this.revealDeadlineNs);
    }

    if (this.hostGraceDeadlineNs !== null && this.getConnectedSeatCount() > 0) {
      consider(this.hostGraceDeadlineNs);
    }

    if (earliestNs === null) return;
    const delayMs = Math.max(1, nsToRemainingMs(nowNs, earliestNs));
    this.timerHandle = setTimeout(() => {
      if (this.destroyed) return;
      const now = process.hrtime.bigint();
      if (this.syncDeadlines(now)) {
        this.broadcastSnapshots(now);
      }
      this.scheduleNextDeadline(now);
    }, delayMs);
    this.timerHandle.unref?.();
  }

  /**
   * Monotonically checks all deadlines (now >= deadline). Returns true if state changed.
   */
  syncDeadlines(nowNs: bigint): boolean {
    if (this.destroyed) return false;
    let changed = false;

    if (this.hostGraceDeadlineNs !== null && nowNs >= this.hostGraceDeadlineNs) {
      const currentHost = this.seats.get(this.hostSeatId);
      if (!currentHost || currentHost.left || !currentHost.connected) {
        if (this.promoteHostIfNeeded()) {
          changed = true;
        }
      } else {
        this.hostGraceDeadlineNs = null;
      }
    }

    if (this.phase === "playing") {
      if (this.claim) {
        if (this.claim.graceDeadlineNs !== null && nowNs >= this.claim.graceDeadlineNs) {
          this.forfeitClaimingSeat(nowNs);
          changed = true;
        } else if (nowNs >= this.claim.claimDeadlineNs) {
          this.forfeitClaimingSeat(nowNs);
          changed = true;
        }
      }
      if (this.phase === "playing" && this.roundDeadlineNs !== null && nowNs >= this.roundDeadlineNs) {
        this.finishRound({
          nowNs,
          outcome: "timeout",
          winnerSeatId: null,
          winningExpr: null,
        });
        changed = true;
      }
    }

    if (this.phase === "round_end" && this.revealDeadlineNs !== null && nowNs >= this.revealDeadlineNs) {
      this.advanceToNextRoundOrFinish(nowNs);
      changed = true;
    }

    return changed;
  }

  private allActiveSeatsForfeited(): boolean {
    let anyActive = false;
    for (const s of this.seats.values()) {
      if (s.left) continue;
      if (!s.connected && !(this.claim && this.claim.seatId === s.seatId)) continue;
      anyActive = true;
      if (!this.forfeitedSeatIds.has(s.seatId)) {
        return false;
      }
    }
    return anyActive;
  }

  private forfeitClaimingSeat(nowNs: bigint): void {
    if (!this.claim) return;
    const seatId = this.claim.seatId;
    this.claim = null;
    this.forfeitedSeatIds.add(seatId);
    if (this.allActiveSeatsForfeited()) {
      this.finishRound({
        nowNs,
        outcome: "all_forfeited",
        winnerSeatId: null,
        winningExpr: null,
      });
    }
  }

  private finishRound(params: {
    nowNs: bigint;
    outcome: RoundResult["outcome"];
    winnerSeatId: string | null;
    winningExpr: string | null;
  }): void {
    const hand = this.currentHand;
    this.claim = null;
    this.roundDeadlineNs = null;
    this.phase = "round_end";
    this.lastRoundResult = {
      roundId: this.roundId,
      outcome: params.outcome,
      winnerSeatId: params.winnerSeatId,
      winningExpr: params.winningExpr,
      sampleSolution: hand?.analysis.preferredSolution?.expr ?? null,
      solvable: hand?.analysis.solvable ?? false,
    };

    const winner = params.winnerSeatId ? this.seats.get(params.winnerSeatId) : undefined;
    const reachedTarget = winner !== undefined && winner.score >= this.config.targetScore;
    if (reachedTarget || this.deckCursor >= this.deckHands.length) {
      this.phase = "finished";
      this.revealDeadlineNs = null;
    } else {
      this.revealDeadlineNs = params.nowNs + msToNs(this.config.roundRevealMs);
    }
  }

  private buildDeckForMatch(): DealtRoundHand[] {
    ensureClassicPrecomputed();
    const seedBytes = crypto.randomBytes(8);
    const seed = seedBytes.readBigUInt64LE(0).toString();
    if (this.config.deckType === "classic_1_9") {
      const dealt = dealClassicDeck(seed, "all");
      return dealt.hands.map((h: ClassicDealtHand) => ({
        hand: h.hand,
        cards: null,
        slots: h.slots,
        analysis: h.analysis,
      }));
    }
    const dealt = dealPlayingCardDeck(
      this.config.deckType,
      seed,
      this.config.guaranteedSolvable,
    );
    return dealt.hands.map((h: PlayingCardDealtHand) => ({
      hand: h.hand,
      cards: h.cards,
      slots: null,
      analysis: solveHandCached(h.hand),
    }));
  }

  private advanceToNextRoundOrFinish(nowNs: bigint): void {
    if (this.deckCursor >= this.deckHands.length) {
      this.phase = "finished";
      this.revealDeadlineNs = null;
      return;
    }
    const nextHand = this.deckHands[this.deckCursor]!;
    this.deckCursor += 1;
    this.roundId += 1;
    this.roundNumber += 1;
    this.currentHand = nextHand;
    this.claim = null;
    this.forfeitedSeatIds.clear();
    this.revealDeadlineNs = null;
    this.roundDeadlineNs = nowNs + msToNs(this.config.roundIdleMs);
    this.phase = "playing";

    for (const s of this.seats.values()) {
      if (this.config.mode === "simultaneous" && !s.left) {
        s.reducer = createReducerState(nextHand.hand);
      } else {
        s.reducer = null;
      }
    }
  }

  private promoteHostIfNeeded(): boolean {
    const currentHost = this.seats.get(this.hostSeatId);
    if (currentHost && !currentHost.left && currentHost.connected) {
      this.hostGraceDeadlineNs = null;
      return false;
    }
    for (const s of this.seats.values()) {
      if (!s.left && s.connected) {
        const changed = this.hostSeatId !== s.seatId;
        this.hostSeatId = s.seatId;
        this.hostGraceDeadlineNs = null;
        return changed;
      }
    }
    for (const s of this.seats.values()) {
      if (!s.left) {
        const changed = this.hostSeatId !== s.seatId;
        this.hostSeatId = s.seatId;
        return changed;
      }
    }
    const hadHost = this.hostSeatId !== "";
    this.hostSeatId = "";
    return hadHost;
  }

  private ensureHostHandoverOnConnect(nowNs: bigint): void {
    const currentHost = this.seats.get(this.hostSeatId);
    if (!currentHost || currentHost.left || !currentHost.connected) {
      if (this.hostGraceDeadlineNs === null || nowNs >= this.hostGraceDeadlineNs) {
        this.promoteHostIfNeeded();
      }
    } else {
      this.hostGraceDeadlineNs = null;
    }
  }

  private pruneSeatTableIfNeeded(nowMs: number): void {
    const maxSeatRecords = 2 * this.tuning.maxSeatsPerRoom;
    if (this.seats.size < maxSeatRecords) return;
    for (const [id, existing] of this.seats.entries()) {
      if (existing.left || (!existing.connected && nowMs > existing.resumeExpiresAtMs)) {
        this.seats.delete(id);
        this.forfeitedSeatIds.delete(id);
      }
    }
  }

  // --- Join & Resume ---

  addSeat(ws: WebSocket, rawNickname: unknown, nowNs: bigint, includeSecret: boolean): { ok: true; seatId: string } | { ok: false; code: string; message: string } {
    const nickname = sanitizeNickname(rawNickname);
    if (!nickname) {
      return { ok: false, code: "INVALID_NICKNAME", message: "Nickname must be 1..24 characters" };
    }
    if (this.getActiveSeatCount() >= this.tuning.maxSeatsPerRoom) {
      return { ok: false, code: "ROOM_FULL", message: "Room is full" };
    }
    const nowMs = Date.now();
    this.pruneSeatTableIfNeeded(nowMs);
    if (this.seats.size >= 2 * this.tuning.maxSeatsPerRoom) {
      return { ok: false, code: "ROOM_FULL", message: "Room seat capacity reached" };
    }

    const seatId = `seat-${this.nextSeatSeq++}`;
    const resumeToken = generateToken(24);
    const resumeExpiresAtMs = nowMs + this.tuning.resumeTokenTtlMs;

    const seat: SeatState = {
      seatId,
      nickname,
      score: 0,
      connected: true,
      left: false,
      connectionGen: 1,
      ws,
      resumeToken,
      resumeExpiresAtMs,
      reducer:
        this.phase === "playing" && this.config.mode === "simultaneous" && this.currentHand
          ? createReducerState(this.currentHand.hand)
          : null,
      cmdDedup: new Map(),
    };
    this.seats.set(seatId, seat);
    this.emptySinceNs = null;
    if (!this.hostSeatId) {
      this.hostSeatId = seatId;
      this.hostGraceDeadlineNs = null;
    } else {
      this.ensureHostHandoverOnConnect(nowNs);
    }
    this.syncDeadlines(nowNs);

    sendJsonSafe(
      ws,
      {
        v: 1,
        type: "welcome",
        roomInstanceId: this.roomInstanceId,
        roomCode: this.roomCode,
        ...(includeSecret ? { inviteSecret: this.inviteSecret } : {}),
        seatId,
        connectionGen: seat.connectionGen,
        resumeToken: seat.resumeToken,
        resumeExpiresAtMs: seat.resumeExpiresAtMs,
      },
      this.tuning.maxOutboundBufferedBytes,
    );
    this.broadcastSnapshots(nowNs);
    this.scheduleNextDeadline(nowNs);
    return { ok: true, seatId };
  }

  resumeSeat(
    ws: WebSocket,
    params: { roomInstanceId: string; seatId: string; resumeToken: string },
    nowNs: bigint,
  ): { ok: true; seatId: string } | { ok: false; code: string; message: string } {
    if (params.roomInstanceId !== this.roomInstanceId) {
      return { ok: false, code: "INVALID_SESSION", message: "Room instance mismatch" };
    }
    const seat = this.seats.get(params.seatId);
    if (!seat || seat.left) {
      return { ok: false, code: "UNKNOWN_SEAT", message: "Seat not found" };
    }
    if (Date.now() > seat.resumeExpiresAtMs || !timingSafeEqualStr(params.resumeToken, seat.resumeToken)) {
      return { ok: false, code: "INVALID_RESUME_TOKEN", message: "Invalid or expired resume token" };
    }

    const oldWs = seat.ws;
    seat.connectionGen += 1;
    seat.ws = ws;
    seat.connected = true;
    this.emptySinceNs = null;

    if (oldWs && oldWs !== ws) {
      try {
        oldWs.close(4001, "Superseded by newer connection");
      } catch {
        try {
          oldWs.terminate();
        } catch {
          // Ignore.
        }
      }
    }

    if (this.claim && this.claim.seatId === seat.seatId) {
      this.claim.graceDeadlineNs = null;
    }
    if (this.hostSeatId === seat.seatId) {
      this.hostGraceDeadlineNs = null;
    } else {
      this.ensureHostHandoverOnConnect(nowNs);
    }
    this.syncDeadlines(nowNs);

    sendJsonSafe(
      ws,
      {
        v: 1,
        type: "welcome",
        roomInstanceId: this.roomInstanceId,
        roomCode: this.roomCode,
        inviteSecret: this.inviteSecret,
        seatId: seat.seatId,
        connectionGen: seat.connectionGen,
        resumeToken: seat.resumeToken,
        resumeExpiresAtMs: seat.resumeExpiresAtMs,
      },
      this.tuning.maxOutboundBufferedBytes,
    );
    this.broadcastSnapshots(nowNs);
    this.scheduleNextDeadline(nowNs);
    return { ok: true, seatId: seat.seatId };
  }

  handleDisconnect(seatId: string, ws: WebSocket, nowNs: bigint): void {
    const seat = this.seats.get(seatId);
    if (!seat || seat.ws !== ws) {
      // Stale socket close after takeover; do not touch active seat!
      return;
    }
    seat.ws = null;
    seat.connected = false;
    if (this.getConnectedSeatCount() === 0 && this.emptySinceNs === null) {
      this.emptySinceNs = nowNs;
    }
    this.syncDeadlines(nowNs);

    if (this.phase === "playing" && this.claim && this.claim.seatId === seatId) {
      const remNs = this.claim.claimDeadlineNs - nowNs;
      if (remNs <= 0n) {
        this.forfeitClaimingSeat(nowNs);
      } else {
        const graceLimit = nowNs + msToNs(this.config.reconnectGraceMs);
        this.claim.graceDeadlineNs = graceLimit < this.claim.claimDeadlineNs ? graceLimit : this.claim.claimDeadlineNs;
      }
    }

    if (this.hostSeatId === seatId) {
      this.hostGraceDeadlineNs = nowNs + msToNs(this.config.reconnectGraceMs);
      if (nowNs >= this.hostGraceDeadlineNs) {
        this.promoteHostIfNeeded();
      }
    }

    this.broadcastSnapshots(nowNs);
    this.scheduleNextDeadline(nowNs);
  }

  // --- Commands ---

  handleCommand(seatId: string, ws: WebSocket, msg: Record<string, unknown>, nowNs: bigint): void {
    const seat = this.seats.get(seatId);
    if (!seat || seat.left || seat.ws !== ws) {
      sendJsonSafe(ws, { v: 1, type: "error", code: "UNAUTHORIZED", message: "Stale or unauthorized socket" }, this.tuning.maxOutboundBufferedBytes);
      return;
    }

    const cmdType = msg["type"];
    const cmdId = typeof msg["cmdId"] === "string" && msg["cmdId"].length <= 64 ? msg["cmdId"] : undefined;

    if (cmdType === "ping") {
      // Note: ping intentionally does NOT call markProgress() so idle rooms evict!
      sendJsonSafe(ws, { v: 1, type: "pong", ...(msg["ts"] !== undefined ? { ts: msg["ts"] } : {}) }, this.tuning.maxOutboundBufferedBytes);
      return;
    }

    const deadlineChanged = this.syncDeadlines(nowNs);

    if (cmdId !== undefined) {
      const prev = seat.cmdDedup.get(cmdId);
      if (prev !== undefined) {
        seat.cmdDedup.delete(cmdId);
        seat.cmdDedup.set(cmdId, prev);
        if (!prev.ok) {
          sendJsonSafe(ws, { v: 1, type: "error", code: prev.error ?? "DUPLICATE_ERROR", message: prev.message ?? "Duplicate command failed", cmdId }, this.tuning.maxOutboundBufferedBytes);
        } else {
          sendJsonSafe(ws, { v: 1, type: "ack", cmdId, duplicate: true }, this.tuning.maxOutboundBufferedBytes);
          sendJsonSafe(ws, this.buildSnapshotForSeat(seat, nowNs), this.tuning.maxOutboundBufferedBytes);
        }
        if (deadlineChanged) {
          this.broadcastSnapshots(nowNs);
          this.scheduleNextDeadline(nowNs);
        }
        return;
      }
    }

    const recordDedup = (res: { ok: boolean; error?: string; message?: string }): void => {
      if (cmdId === undefined) return;
      if (seat.cmdDedup.size >= 64) {
        const oldest = seat.cmdDedup.keys().next().value;
        if (oldest !== undefined) seat.cmdDedup.delete(oldest);
      }
      seat.cmdDedup.set(cmdId, res);
    };

    const fail = (code: string, message: string): void => {
      recordDedup({ ok: false, error: code, message });
      sendJsonSafe(ws, { v: 1, type: "error", code, message, ...(cmdId ? { cmdId } : {}) }, this.tuning.maxOutboundBufferedBytes);
      if (deadlineChanged) {
        this.broadcastSnapshots(nowNs);
      }
      this.scheduleNextDeadline(nowNs);
    };

    const succeed = (broadcastAll = true): void => {
      this.markProgress(nowNs);
      recordDedup({ ok: true });
      if (broadcastAll) {
        this.broadcastSnapshots(nowNs);
      } else {
        sendJsonSafe(ws, this.buildSnapshotForSeat(seat, nowNs), this.tuning.maxOutboundBufferedBytes);
      }
      this.scheduleNextDeadline(nowNs);
    };

    if (cmdType === "leave_room") {
      seat.left = true;
      seat.connected = false;
      seat.ws = null;
      this.seats.delete(seatId);
      this.forfeitedSeatIds.delete(seatId);
      if (this.phase === "playing") {
        if (this.claim && this.claim.seatId === seatId) {
          this.claim = null;
        }
        if (this.allActiveSeatsForfeited()) {
          this.finishRound({
            nowNs,
            outcome: "all_forfeited",
            winnerSeatId: null,
            winningExpr: null,
          });
        }
      }
      if (this.hostSeatId === seatId) {
        this.hostSeatId = "";
        this.hostGraceDeadlineNs = null;
        this.promoteHostIfNeeded();
        const newHost = this.seats.get(this.hostSeatId);
        if (!newHost || !newHost.connected) {
          this.hostGraceDeadlineNs = nowNs;
        }
      }
      if (this.getConnectedSeatCount() === 0 && this.emptySinceNs === null) {
        this.emptySinceNs = nowNs;
      }
      try {
        ws.close(1000, "Left room");
      } catch {
        // Ignore.
      }
      if (this.getActiveSeatCount() === 0) {
        this.destroy(1000, "Room empty");
        this.onRoomEmptyOrEvicted(this.roomCode);
        return;
      }
      // Note: leave_room intentionally does NOT call markProgress(nowNs) so join/leave churn cannot prevent idle eviction.
      this.broadcastSnapshots(nowNs);
      this.scheduleNextDeadline(nowNs);
      return;
    }

    if (cmdType === "start_game") {
      if (seatId !== this.hostSeatId) {
        return fail("NOT_HOST", "Only the room host can start the match");
      }
      if (this.phase !== "lobby" && this.phase !== "finished") {
        return fail("INVALID_PHASE", "Match already in progress");
      }
      for (const s of this.seats.values()) {
        s.score = 0;
      }
      this.deckHands = this.buildDeckForMatch();
      this.deckCursor = 0;
      this.roundNumber = 0;
      this.lastRoundResult = null;
      this.advanceToNextRoundOrFinish(nowNs);
      return succeed(true);
    }

    if (cmdType === "next_round") {
      if (seatId !== this.hostSeatId) {
        return fail("NOT_HOST", "Only the host can advance early");
      }
      if (this.phase !== "round_end") {
        return fail("INVALID_PHASE", "Not at round end");
      }
      this.advanceToNextRoundOrFinish(nowNs);
      return succeed(true);
    }

    // All round actions require active playing phase + matching roundId
    if (this.phase !== "playing" || !this.currentHand) {
      return fail("ROUND_NOT_ACTIVE", "No active round");
    }
    if (msg["roundId"] !== this.roundId) {
      return fail("STALE_ROUND", "Round ID mismatch");
    }

    if (cmdType === "claim_turn") {
      if (this.config.mode !== "claim_lock") {
        return fail("INVALID_MODE", "claim_turn is only valid in Claim-and-Lock mode");
      }
      if (this.forfeitedSeatIds.has(seatId)) {
        return fail("SEAT_FORFEITED", "You already forfeited this round");
      }
      if (this.claim !== null) {
        return fail("ALREADY_CLAIMED", "Another player currently holds the claim");
      }
      this.claim = {
        claimId: this.nextClaimId++,
        seatId,
        claimDeadlineNs: nowNs + msToNs(this.config.shotClockMs),
        graceDeadlineNs: null,
        reducer: createReducerState(this.currentHand.hand),
      };
      return succeed(true);
    }

    if (cmdType === "claim_no_solution") {
      if (this.config.guaranteedSolvable) {
        return fail("INVALID_MODE", "No-solution claims are only allowed in authentic decks");
      }
      if (this.forfeitedSeatIds.has(seatId)) {
        return fail("SEAT_FORFEITED", "You already forfeited this round");
      }
      if (this.config.mode === "claim_lock" && this.claim !== null && this.claim.seatId !== seatId) {
        return fail("ALREADY_CLAIMED", "Another player currently holds the claim");
      }
      if (!this.currentHand.analysis.solvable) {
        seat.score += 2;
        this.finishRound({
          nowNs,
          outcome: "no_solution_claimed",
          winnerSeatId: seatId,
          winningExpr: null,
        });
        return succeed(true);
      } else {
        if (this.claim && this.claim.seatId === seatId) {
          this.claim = null;
        }
        this.forfeitedSeatIds.add(seatId);
        if (this.allActiveSeatsForfeited()) {
          this.finishRound({
            nowNs,
            outcome: "all_forfeited",
            winnerSeatId: null,
            winningExpr: null,
          });
        }
        return succeed(true);
      }
    }

    if (this.forfeitedSeatIds.has(seatId)) {
      return fail("SEAT_FORFEITED", "You already forfeited this round");
    }

    // Acquire authoritative reducer & check claim ownership in Claim-and-Lock
    let targetReducer: ReducerState | null;
    if (this.config.mode === "claim_lock") {
      if (!this.claim || this.claim.seatId !== seatId) {
        return fail("NO_ACTIVE_CLAIM", "You do not hold the active claim");
      }
      if (msg["claimId"] !== this.claim.claimId) {
        return fail("STALE_CLAIM", "Claim ID mismatch");
      }
      targetReducer = this.claim.reducer;
    } else {
      targetReducer = seat.reducer;
    }

    if (cmdType === "apply_step" || cmdType === "undo_step" || cmdType === "reset_reducer") {
      if (!targetReducer) {
        return fail("NO_REDUCER", "Reducer unavailable");
      }
      if (msg["expectedRevision"] !== targetReducer.revision) {
        return fail("REVISION_MISMATCH", "Stale reducer revision");
      }

      let nextState: ReducerState;
      try {
        if (cmdType === "apply_step") {
          const left = msg["leftTileId"];
          const right = msg["rightTileId"];
          const op = msg["op"];
          if (
            typeof left !== "number" ||
            !Number.isInteger(left) ||
            typeof right !== "number" ||
            !Number.isInteger(right) ||
            !isValidOp(op)
          ) {
            return fail("INVALID_ARGUMENT", "Malformed apply_step parameters");
          }
          nextState = applyStep(targetReducer, left, op, right);
        } else if (cmdType === "undo_step") {
          nextState = undoStep(targetReducer);
        } else {
          nextState = resetReducerState(targetReducer);
        }
      } catch (err) {
        const code = err instanceof EngineError ? err.code : "ENGINE_ERROR";
        return fail(code, `Step rejected: ${code}`);
      }

      if (this.config.mode === "claim_lock" && this.claim) {
        this.claim.reducer = nextState;
      } else {
        seat.reducer = nextState;
      }

      if (nextState.status === "solved") {
        const proof = verifyRoundProof({
          hand: this.currentHand.hand,
          reducerState: nextState,
        });
        if (proof.ok) {
          seat.score += 1;
          this.finishRound({
            nowNs,
            outcome: "solved",
            winnerSeatId: seatId,
            winningExpr: proof.winningExpr,
          });
          return succeed(true);
        }
      }

      return succeed(this.config.mode === "claim_lock");
    }

    if (cmdType === "submit_solution") {
      const proof = verifyRoundProof({
        hand: this.currentHand.hand,
        reducerState: targetReducer,
        ...(msg["steps"] !== undefined ? { rawSteps: msg["steps"] } : {}),
        ...(msg["expr"] !== undefined ? { rawExpr: msg["expr"] } : {}),
      });
      if (proof.ok) {
        seat.score += 1;
        this.finishRound({
          nowNs,
          outcome: "solved",
          winnerSeatId: seatId,
          winningExpr: proof.winningExpr,
        });
        return succeed(true);
      }
      if (this.config.mode === "claim_lock") {
        this.forfeitClaimingSeat(nowNs);
        recordDedup({ ok: false, error: proof.error, message: proof.message });
        sendJsonSafe(
          ws,
          { v: 1, type: "error", code: proof.error, message: proof.message, ...(cmdId ? { cmdId } : {}) },
          this.tuning.maxOutboundBufferedBytes,
        );
        this.markProgress(nowNs);
        this.broadcastSnapshots(nowNs);
        this.scheduleNextDeadline(nowNs);
        return;
      }
      return fail(proof.error, proof.message);
    }

    return fail("UNKNOWN_COMMAND", `Unsupported command: ${String(cmdType)}`);
  }

  // --- Snapshots ---

  private buildSnapshotForSeat(seat: SeatState, nowNs: bigint): Record<string, unknown> {
    const hand = this.currentHand;
    const hideDots = this.phase === "playing" && !this.config.guaranteedSolvable;
    const difficultyDots: DifficultyDots | null =
      !hand || hideDots ? null : hand.analysis.difficultyDots;

    const claimView =
      this.claim && this.phase === "playing"
        ? {
            claimId: this.claim.claimId,
            seatId: this.claim.seatId,
            remainingMs: nsToRemainingMs(nowNs, this.claim.claimDeadlineNs),
            graceRemainingMs:
              this.claim.graceDeadlineNs !== null
                ? nsToRemainingMs(nowNs, this.claim.graceDeadlineNs)
                : null,
          }
        : null;

    const activeReducer =
      this.phase === "playing"
        ? this.config.mode === "claim_lock"
          ? this.claim?.seatId === seat.seatId
            ? this.claim.reducer
            : null
          : seat.reducer
        : null;

    const reducerView = activeReducer
      ? {
          tiles: activeReducer.tiles.map((t) => ({
            id: t.id,
            display: formatRationalDisplay(t.value),
            expr: t.expr,
            isDerived: t.isDerived,
          })),
          revision: activeReducer.revision,
          status: activeReducer.status,
          canUndo: activeReducer.history.length > 0,
        }
      : null;

    const seatViews = [];
    for (const s of this.seats.values()) {
      if (s.left) continue;
      seatViews.push({
        seatId: s.seatId,
        nickname: s.nickname,
        score: s.score,
        connected: s.connected,
        forfeited: this.forfeitedSeatIds.has(s.seatId),
      });
    }

    return {
      v: 1,
      type: "snapshot",
      roomInstanceId: this.roomInstanceId,
      roomCode: this.roomCode,
      phase: this.phase,
      mode: this.config.mode,
      deckType: this.config.deckType,
      guaranteedSolvable: this.config.guaranteedSolvable,
      targetScore: this.config.targetScore,
      hostSeatId: this.hostSeatId,
      roundId: this.roundId,
      roundNumber: this.roundNumber,
      totalHands: this.deckHands.length,
      hand: this.phase === "playing" && hand ? hand.hand : null,
      cards: this.phase === "playing" && hand ? hand.cards : null,
      slots: this.phase === "playing" && hand ? hand.slots : null,
      difficultyDots,
      claim: claimView,
      roundRemainingMs:
        this.phase === "playing" && this.roundDeadlineNs !== null
          ? nsToRemainingMs(nowNs, this.roundDeadlineNs)
          : 0,
      forfeitedSeatIds: Array.from(this.forfeitedSeatIds),
      seats: seatViews,
      mySeatId: seat.seatId,
      myReducer: reducerView,
      lastRoundResult: this.lastRoundResult,
    };
  }

  broadcastSnapshots(nowNs: bigint): void {
    if (this.destroyed) return;
    for (const seat of this.seats.values()) {
      if (!seat.left && seat.connected && seat.ws) {
        sendJsonSafe(
          seat.ws,
          this.buildSnapshotForSeat(seat, nowNs),
          this.tuning.maxOutboundBufferedBytes,
        );
      }
    }
  }
}

export class RoomManager {
  readonly rooms = new Map<string, GameRoom>();
  readonly tuning: RoomTuning;

  constructor(tuning: Partial<RoomTuning> = {}) {
    this.tuning = { ...DEFAULT_ROOM_TUNING, ...tuning };
  }

  countActiveRoomsForIp(clientIp: string): number {
    let cnt = 0;
    for (const room of this.rooms.values()) {
      if (room.creatorIp === clientIp) cnt += 1;
    }
    return cnt;
  }

  createRoom(
    rawConfig: unknown,
    nowNs: bigint,
    clientIp = "0.0.0.0",
  ): { ok: true; room: GameRoom } | { ok: false; code: string; message: string } {
    // Always reclaim expired idle/abandoned rooms before enforcing slot caps.
    this.evictIdleRooms(nowNs);
    if (this.countActiveRoomsForIp(clientIp) >= this.tuning.maxActiveRoomsPerIp) {
      return { ok: false, code: "TOO_MANY_ROOMS", message: "Maximum active rooms per IP reached" };
    }
    if (this.rooms.size >= this.tuning.maxRooms) {
      return { ok: false, code: "SERVER_FULL", message: "Maximum concurrent rooms reached" };
    }
    const cfgObj =
      typeof rawConfig === "object" && rawConfig !== null && !Array.isArray(rawConfig)
        ? (rawConfig as Record<string, unknown>)
        : {};

    const deckType = cfgObj["deckType"];
    if (
      deckType !== "classic_1_9" &&
      deckType !== "playing_cards_a10" &&
      deckType !== "playing_cards_ak"
    ) {
      return { ok: false, code: "INVALID_CONFIG", message: "Invalid deckType" };
    }
    const mode = cfgObj["mode"] === "simultaneous" ? "simultaneous" : "claim_lock";
    const targetRaw = cfgObj["targetScore"];
    const targetScore =
      typeof targetRaw === "number" && Number.isInteger(targetRaw) && targetRaw >= 1 && targetRaw <= 50
        ? targetRaw
        : 5;
    const guaranteedSolvable =
      deckType === "classic_1_9"
        ? true
        : typeof cfgObj["guaranteedSolvable"] === "boolean"
          ? cfgObj["guaranteedSolvable"]
          : true;

    const shotClockMs =
      typeof cfgObj["shotClockMs"] === "number" &&
      Number.isInteger(cfgObj["shotClockMs"]) &&
      cfgObj["shotClockMs"] >= 1_000 &&
      cfgObj["shotClockMs"] <= 60_000
        ? cfgObj["shotClockMs"]
        : this.tuning.defaultShotClockMs;

    const roundIdleMs =
      typeof cfgObj["roundIdleMs"] === "number" &&
      Number.isInteger(cfgObj["roundIdleMs"]) &&
      cfgObj["roundIdleMs"] >= 2_000 &&
      cfgObj["roundIdleMs"] <= 300_000
        ? cfgObj["roundIdleMs"]
        : this.tuning.defaultRoundIdleMs;

    const roomCode = generateRoomCode(this.rooms);
    const room = new GameRoom({
      roomCode,
      creatorIp: clientIp,
      config: {
        deckType,
        mode,
        targetScore,
        guaranteedSolvable,
        shotClockMs,
        roundIdleMs,
        reconnectGraceMs: this.tuning.defaultReconnectGraceMs,
        roundRevealMs: this.tuning.defaultRoundRevealMs,
      },
      tuning: this.tuning,
      nowNs,
      onRoomEmptyOrEvicted: (code) => {
        this.rooms.delete(code);
      },
    });
    this.rooms.set(roomCode, room);
    return { ok: true, room };
  }

  getRoom(roomCode: string): GameRoom | undefined {
    return this.rooms.get(roomCode.trim().toUpperCase());
  }

  evictIdleRooms(nowNs: bigint): number {
    const idleTimeoutNs = msToNs(this.tuning.idleRoomTimeoutMs);
    const emptyIdleNs = msToNs(this.tuning.emptyRoomIdleMs);
    let evicted = 0;
    for (const [code, room] of Array.from(this.rooms.entries())) {
      const idleExpired = nowNs - room.getLastProgressNs() >= idleTimeoutNs;
      const emptySince = room.getEmptySinceNs();
      const emptyExpired =
        room.getConnectedSeatCount() === 0 &&
        emptySince !== null &&
        nowNs - emptySince >= emptyIdleNs;
      if (idleExpired || emptyExpired) {
        room.destroy(4008, emptyExpired && !idleExpired ? "Room abandoned timeout" : "Room idle timeout");
        this.rooms.delete(code);
        evicted += 1;
      }
    }
    return evicted;
  }

  destroyAll(): void {
    for (const room of this.rooms.values()) {
      room.destroy(1001, "Server shutting down");
    }
    this.rooms.clear();
  }
}
