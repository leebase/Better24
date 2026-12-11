import {
  MAX_SOLVE_MS,
  type SolveRecord,
  validateSolveRecord,
} from "../../packages/engine/src/index.ts";

export type SurfaceTheme = "modern" | "retro";

const KEY_SURFACE = "better24.surfaceTheme.v1";
const KEY_DECK = "better24.deckId.v1";
const KEY_NICK = "better24.nickname.v1";
const KEY_TELEMETRY = "better24.telemetry.v1";
const KEY_DAILY = "better24.daily.v1";
const SESSION_RESUME_KEY = "better24.ws.resume.v1";

export interface ResumeSession {
  readonly roomCode: string;
  readonly roomInstanceId: string;
  readonly seatId: string;
  readonly resumeToken: string;
  readonly inviteSecret?: string;
}

export interface DailyProgress {
  readonly dateKey: string;
  readonly solvedCount: number;
  readonly totalMs: number;
}

function safeGetLocal(key: string): string | null {
  try {
    return window.localStorage.getItem(key);
  } catch {
    return null;
  }
}

function safeSetLocal(key: string, val: string): void {
  try {
    window.localStorage.setItem(key, val);
  } catch {
    // Ignore quota/private-mode storage errors cleanly.
  }
}

export function loadSurfaceTheme(): SurfaceTheme {
  return safeGetLocal(KEY_SURFACE) === "retro" ? "retro" : "modern";
}

export function saveSurfaceTheme(theme: SurfaceTheme): void {
  safeSetLocal(KEY_SURFACE, theme);
}

export function loadSavedDeckId(): string | null {
  return safeGetLocal(KEY_DECK);
}

export function saveDeckId(deckId: string): void {
  safeSetLocal(KEY_DECK, deckId);
}

export function loadSavedNickname(): string {
  return safeGetLocal(KEY_NICK) ?? "";
}

export function saveNickname(nick: string): void {
  safeSetLocal(KEY_NICK, nick.slice(0, 24));
}

export function loadTelemetryRecords(): SolveRecord[] {
  const raw = safeGetLocal(KEY_TELEMETRY);
  if (!raw) return [];
  try {
    const arr = JSON.parse(raw);
    if (!Array.isArray(arr)) return [];
    const out: SolveRecord[] = [];
    for (const item of arr) {
      try {
        out.push(validateSolveRecord(item));
      } catch {
        // Drop malformed historical records safely.
      }
    }
    return out;
  } catch {
    return [];
  }
}

export function appendTelemetryRecord(record: SolveRecord): SolveRecord[] {
  const clampedMs = Math.max(1, Math.min(MAX_SOLVE_MS, Math.round(record.solveMs)));
  const validated = validateSolveRecord({ ...record, solveMs: clampedMs });
  const existing = loadTelemetryRecords();
  const next = [...existing.slice(-999), validated];
  safeSetLocal(KEY_TELEMETRY, JSON.stringify(next));
  return next;
}

export function clearTelemetryRecords(): void {
  safeSetLocal(KEY_TELEMETRY, "[]");
}

export function loadDailyProgress(dateKey: string): DailyProgress | null {
  const raw = safeGetLocal(KEY_DAILY);
  if (!raw) return null;
  try {
    const parsed = JSON.parse(raw) as Record<string, unknown>;
    if (
      parsed &&
      parsed["dateKey"] === dateKey &&
      typeof parsed["solvedCount"] === "number" &&
      typeof parsed["totalMs"] === "number"
    ) {
      return {
        dateKey,
        solvedCount: parsed["solvedCount"],
        totalMs: parsed["totalMs"],
      };
    }
    return null;
  } catch {
    return null;
  }
}

export function saveDailyProgress(progress: DailyProgress): void {
  safeSetLocal(KEY_DAILY, JSON.stringify(progress));
}

export function loadResumeSession(): ResumeSession | null {
  try {
    const raw = window.sessionStorage.getItem(SESSION_RESUME_KEY);
    if (!raw) return null;
    const obj = JSON.parse(raw) as Record<string, unknown>;
    if (
      obj &&
      typeof obj["roomCode"] === "string" &&
      typeof obj["roomInstanceId"] === "string" &&
      typeof obj["seatId"] === "string" &&
      typeof obj["resumeToken"] === "string"
    ) {
      return {
        roomCode: obj["roomCode"],
        roomInstanceId: obj["roomInstanceId"],
        seatId: obj["seatId"],
        resumeToken: obj["resumeToken"],
        ...(typeof obj["inviteSecret"] === "string" ? { inviteSecret: obj["inviteSecret"] } : {}),
      };
    }
    return null;
  } catch {
    return null;
  }
}

export function saveResumeSession(session: ResumeSession | null): void {
  try {
    if (session === null) {
      window.sessionStorage.removeItem(SESSION_RESUME_KEY);
    } else {
      window.sessionStorage.setItem(SESSION_RESUME_KEY, JSON.stringify(session));
    }
  } catch {
    // Ignore storage restriction.
  }
}
