import {
  EngineError,
  type HandAnalysis,
  type Op,
  type ReducerState,
  applyStep,
  canonicalizeAst,
  createReducerState,
  formatHandKey,
  getAllClassic495Analyses,
  isValidOp,
  parseNormalizedExpr,
  solveHand,
  validateHand,
  verifyExpression,
} from "../../packages/engine/src/index.ts";

const classicByHandKey = new Map<string, HandAnalysis>();
let classicPrecomputed = false;

export function ensureClassicPrecomputed(): void {
  if (classicPrecomputed) return;
  for (const analysis of getAllClassic495Analyses()) {
    classicByHandKey.set(analysis.handKey, analysis);
  }
  classicPrecomputed = true;
}

const playingCardCache = new Map<string, HandAnalysis>();
const MAX_PLAYING_CACHE = 4096;

export function solveHandCached(rawHand: readonly number[]): HandAnalysis {
  ensureClassicPrecomputed();
  const hand = validateHand(rawHand);
  const handKey = formatHandKey(hand);

  const classicHit = classicByHandKey.get(handKey);
  if (classicHit !== undefined) {
    return classicHit;
  }

  const cached = playingCardCache.get(handKey);
  if (cached !== undefined) {
    playingCardCache.delete(handKey);
    playingCardCache.set(handKey, cached);
    return cached;
  }

  const computed = solveHand(hand);
  if (playingCardCache.size >= MAX_PLAYING_CACHE) {
    const oldest = playingCardCache.keys().next().value;
    if (oldest !== undefined) {
      playingCardCache.delete(oldest);
    }
  }
  playingCardCache.set(handKey, computed);
  return computed;
}

export interface SubmittedStepInput {
  readonly leftTileId: number;
  readonly op: Op;
  readonly rightTileId: number;
}

export type ProofVerifyResult =
  | { readonly ok: true; readonly winningExpr: string; readonly canonicalKey: string }
  | { readonly ok: false; readonly error: string; readonly message: string };

function parseSubmittedSteps(raw: unknown): SubmittedStepInput[] | null {
  if (!Array.isArray(raw) || raw.length !== 3) return null;
  const out: SubmittedStepInput[] = [];
  for (const item of raw) {
    if (typeof item !== "object" || item === null || Array.isArray(item)) return null;
    const obj = item as Record<string, unknown>;
    const leftTileId = obj["leftTileId"];
    const rightTileId = obj["rightTileId"];
    const op = obj["op"];
    if (
      typeof leftTileId !== "number" ||
      !Number.isInteger(leftTileId) ||
      typeof rightTileId !== "number" ||
      !Number.isInteger(rightTileId) ||
      !isValidOp(op)
    ) {
      return null;
    }
    out.push({ leftTileId, op, rightTileId });
  }
  return out;
}

/**
 * Authoritative P1-A5 proof verifier:
 * - Replays 3 legal merges from the server's ordered hand, OR
 * - Verifies a strict <=128-byte expression via verifyExpression, OR
 * - If BOTH are supplied, requires both to equal 24/1 with matching canonicalKey, OR
 * - If neither is supplied, requires the seat's server-side reducer to already be solved.
 */
export function verifyRoundProof(params: {
  readonly hand: readonly [number, number, number, number];
  readonly reducerState: ReducerState | null;
  readonly rawSteps?: unknown;
  readonly rawExpr?: unknown;
}): ProofVerifyResult {
  const hasSteps = params.rawSteps !== undefined;
  const hasExpr = params.rawExpr !== undefined;

  let stepsCanonKey: string | null = null;
  let stepsExpr: string | null = null;

  if (hasSteps) {
    const steps = parseSubmittedSteps(params.rawSteps);
    if (steps === null) {
      return { ok: false, error: "INVALID_STEPS", message: "Expected exactly 3 valid merge steps" };
    }
    let state = createReducerState(params.hand);
    try {
      for (const st of steps) {
        state = applyStep(state, st.leftTileId, st.op, st.rightTileId);
      }
    } catch (err) {
      const code = err instanceof EngineError ? err.code : "INVALID_STEPS";
      return { ok: false, error: code, message: `Step replay failed (${code})` };
    }
    if (state.status !== "solved" || state.tiles.length !== 1) {
      return { ok: false, error: "NOT_24", message: "Submitted steps do not evaluate to 24" };
    }
    const finalExpr = state.tiles[0]!.expr;
    stepsExpr = finalExpr;
    stepsCanonKey = canonicalizeAst(parseNormalizedExpr(finalExpr)).canonicalKey;
  }

  let exprCanonKey: string | null = null;
  let normalizedExpr: string | null = null;

  if (hasExpr) {
    if (typeof params.rawExpr !== "string") {
      return { ok: false, error: "INVALID_EXPR", message: "Expression must be a string" };
    }
    try {
      const res = verifyExpression(params.hand, params.rawExpr);
      if (!res.equals24) {
        return { ok: false, error: "NOT_24", message: "Expression does not evaluate to 24" };
      }
      exprCanonKey = res.canonicalKey;
      normalizedExpr = res.normalizedExpr;
    } catch (err) {
      const code = err instanceof EngineError ? err.code : "INVALID_EXPR";
      return { ok: false, error: code, message: `Expression rejected (${code})` };
    }
  }

  if (hasSteps && hasExpr) {
    if (stepsCanonKey !== exprCanonKey) {
      return {
        ok: false,
        error: "PROOF_MISMATCH",
        message: "Submitted steps and expression do not share the same canonical derivation",
      };
    }
    return {
      ok: true,
      winningExpr: normalizedExpr!,
      canonicalKey: exprCanonKey!,
    };
  }

  if (hasSteps) {
    return {
      ok: true,
      winningExpr: stepsExpr!,
      canonicalKey: stepsCanonKey!,
    };
  }

  if (hasExpr) {
    return {
      ok: true,
      winningExpr: normalizedExpr!,
      canonicalKey: exprCanonKey!,
    };
  }

  // Neither steps nor expr supplied -> require existing solved reducer state
  if (params.reducerState && params.reducerState.status === "solved" && params.reducerState.tiles.length === 1) {
    const finalExpr = params.reducerState.tiles[0]!.expr;
    const canonicalKey = canonicalizeAst(parseNormalizedExpr(finalExpr)).canonicalKey;
    return {
      ok: true,
      winningExpr: finalExpr,
      canonicalKey,
    };
  }

  return { ok: false, error: "NOT_SOLVED", message: "No valid solution supplied or reached" };
}
