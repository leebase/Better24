import {
  type ClassicSlot,
  type DeckType,
  type DifficultyDots,
  type Op,
  type PlayingCard,
} from "../../packages/engine/src/index.ts";
import { loadResumeSession, saveResumeSession } from "./storage.ts";

export type RoomMode = "claim_lock" | "simultaneous";
export type RoomPhase = "lobby" | "playing" | "round_end" | "finished";

export interface RoomSeatView {
  readonly seatId: string;
  readonly nickname: string;
  readonly score: number;
  readonly connected: boolean;
  readonly forfeited: boolean;
}

export interface RoomReducerTileView {
  readonly id: number;
  readonly display: string;
  readonly expr: string;
  readonly isDerived: boolean;
}

export interface RoomReducerView {
  readonly tiles: readonly RoomReducerTileView[];
  readonly revision: number;
  readonly status: "in_progress" | "solved" | "dead_end";
  readonly canUndo: boolean;
}

export interface RoomClaimView {
  readonly claimId: number;
  readonly seatId: string;
  readonly remainingMs: number;
  readonly graceRemainingMs: number | null;
}

export interface RoomRoundResultView {
  readonly roundId: number;
  readonly outcome: "solved" | "no_solution_claimed" | "all_forfeited" | "timeout";
  readonly winnerSeatId: string | null;
  readonly winningExpr: string | null;
  readonly sampleSolution: string | null;
  readonly solvable: boolean;
}

export interface RoomSnapshot {
  readonly v: 1;
  readonly type: "snapshot";
  readonly roomInstanceId: string;
  readonly roomCode: string;
  readonly phase: RoomPhase;
  readonly mode: RoomMode;
  readonly deckType: DeckType;
  readonly guaranteedSolvable: boolean;
  readonly targetScore: number;
  readonly hostSeatId: string;
  readonly roundId: number;
  readonly roundNumber: number;
  readonly totalHands: number;
  readonly hand: readonly [number, number, number, number] | null;
  readonly cards: readonly PlayingCard[] | null;
  readonly slots: readonly ClassicSlot[] | null;
  readonly difficultyDots: DifficultyDots | null;
  readonly claim: RoomClaimView | null;
  readonly roundRemainingMs: number;
  readonly forfeitedSeatIds: readonly string[];
  readonly seats: readonly RoomSeatView[];
  readonly mySeatId: string;
  readonly myReducer: RoomReducerView | null;
  readonly lastRoundResult: RoomRoundResultView | null;
}

export interface WelcomePayload {
  readonly v: 1;
  readonly type: "welcome";
  readonly roomInstanceId: string;
  readonly roomCode: string;
  readonly inviteSecret?: string;
  readonly seatId: string;
  readonly connectionGen: number;
  readonly resumeToken: string;
  readonly resumeExpiresAtMs: number;
}

export interface ServerErrorPayload {
  readonly v: 1;
  readonly type: "error";
  readonly code: string;
  readonly message: string;
  readonly cmdId?: string;
}

export interface RoomClientCallbacks {
  onStatusChange: (status: "disconnected" | "connecting" | "connected") => void;
  onWelcome: (welcome: WelcomePayload) => void;
  onSnapshot: (snapshot: RoomSnapshot) => void;
  onError: (err: ServerErrorPayload) => void;
}

export function parseJoinHash(hash: string): { roomCode: string; inviteSecret: string } | null {
  if (!hash.startsWith("#join=")) return null;
  const body = hash.slice("#join=".length);
  const parts = body.split(":");
  if (parts.length !== 2) return null;
  const roomCode = (parts[0] ?? "").trim().toUpperCase();
  const inviteSecret = (parts[1] ?? "").trim();
  if (!/^[A-Z0-9]{6}$/.test(roomCode) || inviteSecret.length < 8) {
    return null;
  }
  return { roomCode, inviteSecret };
}

export class FriendsWsClient {
  private ws: WebSocket | null = null;
  private cmdSeq = 0;
  private readonly callbacks: RoomClientCallbacks;
  private inviteSecretCache: string | null = null;
  private heartbeatTimer: number | null = null;
  private readonly heartbeatIntervalMs: number;

  constructor(callbacks: RoomClientCallbacks, heartbeatIntervalMs = 25_000) {
    this.callbacks = callbacks;
    this.heartbeatIntervalMs = heartbeatIntervalMs;
  }

  private nextCmdId(): string {
    this.cmdSeq += 1;
    return `c-${Date.now()}-${this.cmdSeq}`;
  }

  private wsUrl(): string {
    const proto = window.location.protocol === "https:" ? "wss:" : "ws:";
    return `${proto}//${window.location.host}/ws`;
  }

  getInviteSecret(): string | null {
    return this.inviteSecretCache ?? loadResumeSession()?.inviteSecret ?? null;
  }

  isOpen(): boolean {
    return this.ws !== null && this.ws.readyState === WebSocket.OPEN;
  }

  private stopHeartbeat(): void {
    if (this.heartbeatTimer !== null) {
      window.clearInterval(this.heartbeatTimer);
      this.heartbeatTimer = null;
    }
  }

  private startHeartbeat(ws: WebSocket): void {
    this.stopHeartbeat();
    this.heartbeatTimer = window.setInterval(() => {
      if (this.ws !== ws || ws.readyState !== WebSocket.OPEN) {
        this.stopHeartbeat();
        return;
      }
      ws.send(JSON.stringify({ v: 1, type: "ping", ts: Date.now() }));
    }, this.heartbeatIntervalMs);
  }

  disconnect(): void {
    this.stopHeartbeat();
    if (this.ws) {
      try {
        this.ws.close(1000, "Client disconnect");
      } catch {
        // Ignore close error.
      }
      this.ws = null;
    }
    this.callbacks.onStatusChange("disconnected");
  }

  private connectAndSend(firstMsg: Record<string, unknown>): void {
    this.disconnect();
    this.callbacks.onStatusChange("connecting");
    const ws = new WebSocket(this.wsUrl());
    this.ws = ws;

    ws.addEventListener("open", () => {
      if (this.ws !== ws) return;
      this.callbacks.onStatusChange("connected");
      ws.send(JSON.stringify(firstMsg));
      this.startHeartbeat(ws);
    });

    ws.addEventListener("message", (ev) => {
      if (this.ws !== ws || typeof ev.data !== "string") return;
      let parsed: Record<string, unknown>;
      try {
        parsed = JSON.parse(ev.data) as Record<string, unknown>;
      } catch {
        return;
      }
      if (parsed["v"] !== 1) return;
      if (parsed["type"] === "pong") {
        return;
      }
      if (parsed["type"] === "welcome") {
        const w = parsed as unknown as WelcomePayload;
        if (w.inviteSecret) {
          this.inviteSecretCache = w.inviteSecret;
        }
        saveResumeSession({
          roomCode: w.roomCode,
          roomInstanceId: w.roomInstanceId,
          seatId: w.seatId,
          resumeToken: w.resumeToken,
          ...(this.inviteSecretCache ? { inviteSecret: this.inviteSecretCache } : {}),
        });
        this.callbacks.onWelcome(w);
      } else if (parsed["type"] === "snapshot") {
        this.callbacks.onSnapshot(parsed as unknown as RoomSnapshot);
      } else if (parsed["type"] === "error") {
        this.callbacks.onError(parsed as unknown as ServerErrorPayload);
      }
    });

    ws.addEventListener("close", () => {
      if (this.ws !== ws) return;
      this.stopHeartbeat();
      this.ws = null;
      this.callbacks.onStatusChange("disconnected");
    });

    ws.addEventListener("error", () => {
      if (this.ws !== ws) return;
      this.callbacks.onError({
        v: 1,
        type: "error",
        code: "WS_CONNECTION_ERROR",
        message: "WebSocket connection failed. Check server availability.",
      });
    });
  }

  createRoom(params: {
    nickname: string;
    deckType: DeckType;
    mode: RoomMode;
    targetScore: number;
    guaranteedSolvable: boolean;
  }): void {
    this.inviteSecretCache = null;
    this.connectAndSend({
      v: 1,
      type: "create_room",
      cmdId: this.nextCmdId(),
      nickname: params.nickname,
      config: {
        deckType: params.deckType,
        mode: params.mode,
        targetScore: params.targetScore,
        guaranteedSolvable: params.guaranteedSolvable,
      },
    });
  }

  joinRoom(params: { roomCode: string; inviteSecret: string; nickname: string }): void {
    this.inviteSecretCache = params.inviteSecret;
    this.connectAndSend({
      v: 1,
      type: "join_room",
      cmdId: this.nextCmdId(),
      roomCode: params.roomCode.trim().toUpperCase(),
      inviteSecret: params.inviteSecret.trim(),
      nickname: params.nickname,
    });
  }

  tryResume(): boolean {
    const saved = loadResumeSession();
    if (!saved) return false;
    this.inviteSecretCache = saved.inviteSecret ?? null;
    this.connectAndSend({
      v: 1,
      type: "resume_seat",
      cmdId: this.nextCmdId(),
      roomCode: saved.roomCode,
      roomInstanceId: saved.roomInstanceId,
      seatId: saved.seatId,
      resumeToken: saved.resumeToken,
    });
    return true;
  }

  send(msg: Record<string, unknown>): void {
    if (!this.ws || this.ws.readyState !== WebSocket.OPEN) return;
    this.ws.send(JSON.stringify({ v: 1, cmdId: this.nextCmdId(), ...msg }));
  }

  startGame(): void {
    this.send({ type: "start_game" });
  }

  claimTurn(roundId: number): void {
    this.send({ type: "claim_turn", roundId });
  }

  applyStep(params: {
    roundId: number;
    claimId?: number;
    expectedRevision: number;
    leftTileId: number;
    op: Op;
    rightTileId: number;
  }): void {
    this.send({ type: "apply_step", ...params });
  }

  undoStep(params: { roundId: number; claimId?: number; expectedRevision: number }): void {
    this.send({ type: "undo_step", ...params });
  }

  resetReducer(params: { roundId: number; claimId?: number; expectedRevision: number }): void {
    this.send({ type: "reset_reducer", ...params });
  }

  submitExpr(params: { roundId: number; claimId?: number; expr: string }): void {
    this.send({ type: "submit_solution", ...params });
  }

  claimNoSolution(roundId: number): void {
    this.send({ type: "claim_no_solution", roundId });
  }

  nextRound(): void {
    this.send({ type: "next_round" });
  }

  leaveRoom(): void {
    this.send({ type: "leave_room" });
    saveResumeSession(null);
    this.inviteSecretCache = null;
    this.disconnect();
  }
}
