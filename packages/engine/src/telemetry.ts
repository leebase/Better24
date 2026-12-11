import { type DeckType } from "./decks.ts";
import { EngineError, compareAscii } from "./rational.ts";
import { type DifficultyDots } from "./solver.ts";

export interface SolveRecord {
  readonly handKey: string;
  readonly deckType: DeckType;
  readonly mathDots: DifficultyDots;
  readonly solveMs: number;
  readonly hintsUsed: 0 | 1 | 2 | 3;
  readonly solved: boolean;
}

export interface SolveRate {
  readonly solved: number;
  readonly attempts: number;
}

export type DriftClassification =
  | "insufficient_data"
  | "easier_than_math"
  | "harder_than_math"
  | "matches";

export interface TierSummary {
  readonly deckType: DeckType;
  readonly mathDots: DifficultyDots;
  readonly attempts: number;
  readonly solvedCount: number;
  readonly solveRate: SolveRate;
  readonly medianSolveMs: number | null;
}

export interface HandSummary {
  readonly deckType: DeckType;
  readonly mathDots: DifficultyDots;
  readonly handKey: string;
  readonly attempts: number;
  readonly solvedCount: number;
  readonly solveRate: SolveRate;
  readonly medianSolveMs: number | null;
  readonly drift: DriftClassification;
}

export interface TelemetrySummary {
  readonly tiers: readonly TierSummary[];
  readonly hands: readonly HandSummary[];
}

const VALID_CANONICAL_PART_RE = /^[1-9][0-9]*$/;

export function isValidHandKey(handKey: unknown): handKey is string {
  if (typeof handKey !== "string") return false;
  const parts = handKey.split(",");
  if (parts.length !== 4) return false;
  const nums: number[] = [];
  for (const part of parts) {
    if (!VALID_CANONICAL_PART_RE.test(part)) return false;
    const n = Number(part);
    if (!Number.isInteger(n) || n < 1 || n > 24) return false;
    nums.push(n);
  }
  return nums[0]! <= nums[1]! && nums[1]! <= nums[2]! && nums[2]! <= nums[3]!;
}

function isValidDeckType(deckType: unknown): deckType is DeckType {
  return (
    deckType === "classic_1_9" ||
    deckType === "playing_cards_a10" ||
    deckType === "playing_cards_ak"
  );
}

export const MAX_SOLVE_MS = 9_007_199_254_740_991; // 2^53 - 1

export function validateSolveRecord(record: unknown): SolveRecord {
  if (typeof record !== "object" || record === null || Array.isArray(record)) {
    throw new EngineError("INVALID_TELEMETRY_RECORD");
  }
  const rec = record as Record<string, unknown>;
  if (!isValidHandKey(rec["handKey"])) {
    throw new EngineError("INVALID_TELEMETRY_RECORD");
  }
  if (!isValidDeckType(rec["deckType"])) {
    throw new EngineError("INVALID_TELEMETRY_RECORD");
  }
  const mathDots = rec["mathDots"];
  if (
    typeof mathDots !== "number" ||
    !Number.isInteger(mathDots) ||
    (mathDots !== 1 && mathDots !== 2 && mathDots !== 3)
  ) {
    throw new EngineError("INVALID_TELEMETRY_RECORD");
  }
  const solveMs = rec["solveMs"];
  if (
    typeof solveMs !== "number" ||
    !Number.isInteger(solveMs) ||
    !Number.isSafeInteger(solveMs) ||
    solveMs < 1 ||
    solveMs > MAX_SOLVE_MS
  ) {
    throw new EngineError("INVALID_TELEMETRY_RECORD");
  }
  const hintsUsed = rec["hintsUsed"];
  if (
    typeof hintsUsed !== "number" ||
    !Number.isInteger(hintsUsed) ||
    hintsUsed < 0 ||
    hintsUsed > 3
  ) {
    throw new EngineError("INVALID_TELEMETRY_RECORD");
  }
  const solved = rec["solved"];
  if (typeof solved !== "boolean") {
    throw new EngineError("INVALID_TELEMETRY_RECORD");
  }
  return {
    handKey: rec["handKey"],
    deckType: rec["deckType"],
    mathDots,
    solveMs,
    hintsUsed: hintsUsed as 0 | 1 | 2 | 3,
    solved,
  };
}

function computeMedianSolveMs(records: readonly SolveRecord[]): {
  readonly solvedCount: number;
  readonly medianSolveMs: number | null;
} {
  const solvedTimes: number[] = [];
  for (const r of records) {
    if (r.solved) {
      solvedTimes.push(r.solveMs);
    }
  }
  const count = solvedTimes.length;
  if (count === 0) {
    return { solvedCount: 0, medianSolveMs: null };
  }
  solvedTimes.sort((a, b) => a - b);
  if (count % 2 === 1) {
    return { solvedCount: count, medianSolveMs: solvedTimes[(count - 1) / 2]! };
  }
  const a = BigInt(solvedTimes[count / 2 - 1]!);
  const b = BigInt(solvedTimes[count / 2]!);
  return { solvedCount: count, medianSolveMs: Number((a + b) / 2n) };
}

function classifyDrift(
  solvedCount: number,
  medianSolveMs: number | null,
  baseline: number | null,
): DriftClassification {
  if (solvedCount < 5 || baseline === null || medianSolveMs === null) {
    return "insufficient_data";
  }
  const m = BigInt(medianSolveMs);
  const b = BigInt(baseline);
  if (5n * m <= 4n * b) {
    return "easier_than_math";
  }
  if (4n * m >= 5n * b) {
    return "harder_than_math";
  }
  return "matches";
}

export function summarizeTelemetry(rawRecords: readonly unknown[]): TelemetrySummary {
  if (!Array.isArray(rawRecords)) {
    throw new EngineError("INVALID_TELEMETRY_RECORD");
  }
  const records: SolveRecord[] = rawRecords.map(validateSolveRecord);

  const tierMap = new Map<string, SolveRecord[]>();
  const handMap = new Map<string, SolveRecord[]>();

  for (const rec of records) {
    const tierKey = `${rec.deckType}\0${rec.mathDots}`;
    let tList = tierMap.get(tierKey);
    if (tList === undefined) {
      tList = [];
      tierMap.set(tierKey, tList);
    }
    tList.push(rec);

    const handGroupKey = `${rec.deckType}\0${rec.mathDots}\0${rec.handKey}`;
    let hList = handMap.get(handGroupKey);
    if (hList === undefined) {
      hList = [];
      handMap.set(handGroupKey, hList);
    }
    hList.push(rec);
  }

  const tiers: TierSummary[] = [];
  const tierBaselineMap = new Map<string, number | null>();

  for (const [tierKey, group] of tierMap.entries()) {
    const first = group[0]!;
    const { solvedCount, medianSolveMs } = computeMedianSolveMs(group);
    tierBaselineMap.set(tierKey, medianSolveMs);
    tiers.push({
      deckType: first.deckType,
      mathDots: first.mathDots,
      attempts: group.length,
      solvedCount,
      solveRate: { solved: solvedCount, attempts: group.length },
      medianSolveMs,
    });
  }

  tiers.sort((a, b) => {
    const d = compareAscii(a.deckType, b.deckType);
    if (d !== 0) return d;
    return a.mathDots - b.mathDots;
  });

  const hands: HandSummary[] = [];
  for (const group of handMap.values()) {
    const first = group[0]!;
    const tierKey = `${first.deckType}\0${first.mathDots}`;
    const baseline = tierBaselineMap.get(tierKey) ?? null;
    const { solvedCount, medianSolveMs } = computeMedianSolveMs(group);
    hands.push({
      deckType: first.deckType,
      mathDots: first.mathDots,
      handKey: first.handKey,
      attempts: group.length,
      solvedCount,
      solveRate: { solved: solvedCount, attempts: group.length },
      medianSolveMs,
      drift: classifyDrift(solvedCount, medianSolveMs, baseline),
    });
  }

  hands.sort((a, b) => {
    const d = compareAscii(a.deckType, b.deckType);
    if (d !== 0) return d;
    if (a.mathDots !== b.mathDots) return a.mathDots - b.mathDots;
    return compareAscii(a.handKey, b.handKey);
  });

  return { tiers, hands };
}
