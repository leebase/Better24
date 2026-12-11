import { describe, it } from "node:test";
import assert from "node:assert/strict";
import {
  EngineError,
  RATIONAL_MAX,
  SplitMix64,
  addRational,
  applyStep,
  canonicalizeAst,
  createReducerState,
  dealClassicDeck,
  dealPlayingCardDeck,
  divRational,
  formatAst,
  formatRationalDisplay,
  getAllClassic495Analyses,
  getHint,
  makeRational,
  parseNormalizedExpr,
  resetReducerState,
  simulateBotDecision,
  solveHand,
  subRational,
  summarizeTelemetry,
  undoStep,
  verifyExpression,
} from "../src/index.ts";

describe("Rational A1", () => {
  it("normalizes zero, negative denominators, and checks bounds", () => {
    assert.deepEqual(makeRational(0n, 5n), { num: 0n, den: 1n });
    assert.deepEqual(makeRational(4n, -6n), { num: -2n, den: 3n });
    assert.equal(formatRationalDisplay(makeRational(24n, 1n)), "24");
    assert.equal(formatRationalDisplay(makeRational(-8n, 3n)), "-8/3");

    const halfM = makeRational(RATIONAL_MAX, 2n);
    assert.deepEqual(addRational(halfM, halfM), { num: RATIONAL_MAX, den: 1n });

    assert.throws(
      () => addRational(makeRational(RATIONAL_MAX, 1n), makeRational(1n, 1n)),
      (err) => err instanceof EngineError && err.code === "OVERFLOW",
    );
    assert.throws(
      () => subRational(makeRational(-RATIONAL_MAX, 1n), makeRational(1n, 1n)),
      (err) => err instanceof EngineError && err.code === "OVERFLOW",
    );
    assert.throws(
      () => makeRational(-9223372036854775808n, 1n),
      (err) => err instanceof EngineError && err.code === "OVERFLOW",
    );
    assert.throws(
      () => divRational(makeRational(1n, 1n), makeRational(0n, 1n)),
      (err) => err instanceof EngineError && err.code === "DIV_BY_ZERO",
    );
  });
});

describe("Canonicalization & Formatting A2/A3", () => {
  it("produces identical keys for sign-hoisted equivalent products and round-trips AST", () => {
    const a = canonicalizeAst(parseNormalizedExpr("(7 - 3) * (8 - 2)"));
    const b = canonicalizeAst(parseNormalizedExpr("(3 - 7) * (2 - 8)"));
    const c = canonicalizeAst(parseNormalizedExpr("(7 - 3) * (2 - 8)"));
    assert.equal(a.canonicalKey, "+:P([S([L(7)]|[L(3)]),S([L(8)]|[L(2)])]|[])");
    assert.equal(a.canonicalKey, b.canonicalKey);
    assert.equal(c.canonicalKey, "-:P([S([L(7)]|[L(3)]),S([L(8)]|[L(2)])]|[])");

    assert.throws(
      () => canonicalizeAst(parseNormalizedExpr("4 / (2 / (3 - 3))")),
      (err) => err instanceof EngineError && err.code === "DIV_BY_ZERO",
    );

    const ast = parseNormalizedExpr("8 * (3 / 2) * 2");
    assert.equal(formatAst(ast), "8 * (3 / 2) * 2");
    assert.deepEqual(parseNormalizedExpr(formatAst(ast)), ast);
  });

  it("solves all 495 classic hands with exact counts", () => {
    const all = getAllClassic495Analyses();
    assert.equal(all.length, 495);
    const solvable = all.filter((x) => x.solvable);
    assert.equal(solvable.length, 404);
    assert.equal(all.length - solvable.length, 91);

    const hard = solveHand([3, 3, 8, 8]);
    assert.equal(hard.solvable, true);
    assert.equal(hard.requiresFraction, true);
    assert.equal(hard.difficultyDots, 3);
    assert.equal(hard.preferredSolution?.expr, "8 / (3 - 8 / 3)");
  });
});

describe("Reducer A4", () => {
  it("handles solve, undo, reset, dead_end, and strict error precedence", () => {
    let s = createReducerState([3, 3, 8, 8]);
    s = applyStep(s, 2, "div", 0); // 8 / 3 -> id 4
    s = applyStep(s, 1, "sub", 4); // 3 - 8/3 = 1/3 -> id 5
    s = applyStep(s, 3, "div", 5); // 8 / (1/3) = 24 -> id 6
    assert.equal(s.status, "solved");
    assert.equal(s.revision, 3);

    assert.throws(
      () => applyStep(s, 6, "add", 6),
      (err) => err instanceof EngineError && err.code === "TERMINAL_STATE",
    );
    assert.throws(
      () => applyStep(s, 6, "pow", 6),
      (err) => err instanceof EngineError && err.code === "INVALID_OP",
    );

    s = undoStep(s);
    assert.equal(s.status, "in_progress");
    assert.equal(s.nextTileId, 6);
    assert.equal(s.revision, 4);

    assert.throws(
      () => applyStep(s, 0, "add", 0),
      (err) => err instanceof EngineError && err.code === "SAME_TILE",
    );
    assert.throws(
      () => applyStep(s, 0, "add", 99),
      (err) => err instanceof EngineError && err.code === "UNKNOWN_TILE",
    );

    s = resetReducerState(s);
    assert.equal(s.tiles.length, 4);
    assert.equal(s.nextTileId, 4);
    assert.equal(s.revision, 5);
    assert.equal(undoStep(s).revision, 5);
  });
});

describe("Parser A5", () => {
  it("enforces strict precedence, allowlist, 128-byte cap, and Unicode glyphs", () => {
    const ok = verifyExpression([3, 3, 8, 8], "8 ÷ (3 − 8 ÷ 3)");
    assert.equal(ok.equals24, true);
    assert.equal(ok.normalizedExpr, "8 / (3 - 8 / 3)");

    assert.throws(
      () => verifyExpression([1, 2, 3, 25], "1+2+3+25"),
      (err) => err instanceof EngineError && err.code === "INVALID_HAND",
    );
    assert.throws(
      () => verifyExpression([1, 2, 3, 4], "−".repeat(43)),
      (err) => err instanceof EngineError && err.code === "INPUT_TOO_LONG",
    );
    assert.throws(
      () => verifyExpression([1, 2, 3, 4], "   "),
      (err) => err instanceof EngineError && err.code === "EMPTY_INPUT",
    );
    assert.throws(
      () => verifyExpression([1, 2, 3, 4], "\t"),
      (err) => err instanceof EngineError && err.code === "SYNTAX_ERROR",
    );
    assert.throws(
      () => verifyExpression([1, 2, 3, 4], "1 2 + 3 + 4"),
      (err) => err instanceof EngineError && err.code === "SYNTAX_ERROR",
    );
    assert.throws(
      () => verifyExpression([1, 2, 3, 8], "08 + 1 + 2 + 3"),
      (err) => err instanceof EngineError && err.code === "SYNTAX_ERROR",
    );
    assert.throws(
      () => verifyExpression([1, 2, 3, 4], "99999999999999999999999 + 1 + 2 + 3"),
      (err) => err instanceof EngineError && err.code === "WRONG_NUMBERS",
    );
    assert.throws(
      () => verifyExpression([3, 3, 4, 2], "4 / (2 / (3 - 3))"),
      (err) => err instanceof EngineError && err.code === "DIV_BY_ZERO",
    );
  });
});

describe("Hints, Decks, Bots & Telemetry A6-A9", () => {
  it("produces 3-tier hints, deals decks, replays bot decisions, and aggregates telemetry", () => {
    const analysis = solveHand([3, 3, 8, 8]);
    assert.equal(getHint(analysis, 1).message, "Final step uses division (÷)");
    assert.equal(getHint(analysis, 2).message, "Try combining 8 ÷ 3 = 8/3");
    assert.equal(getHint(analysis, 3).message, "8 / (3 - 8 / 3) = 24 (1 distinct solution)");

    const unsolv = solveHand([1, 1, 1, 1]);
    assert.equal(getHint(unsolv, 2).kind, "unsolvable");

    const classic = dealClassicDeck(42n, 3, 5);
    assert.equal(classic.hands.length, 5);
    assert.equal(classic.exhausted, false);

    const a10 = dealPlayingCardDeck("playing_cards_a10", 123n, true);
    assert.equal(a10.exhausted, true);
    assert.ok(a10.hands.every((h) => h.analysis.solvable));

    const bot = simulateBotDecision(1n, [3, 3, 8, 8], "master");
    if (bot.willSolve) {
      let state = createReducerState([3, 3, 8, 8]);
      for (const step of bot.executionSteps) {
        state = applyStep(state, step.leftTileId, step.op, step.rightTileId);
      }
      assert.equal(state.status, "solved");
    }

    const summary = summarizeTelemetry([
      { handKey: "1,2,3,4", deckType: "classic_1_9", mathDots: 1, solveMs: 1000, hintsUsed: 0, solved: true },
      { handKey: "1,2,3,4", deckType: "classic_1_9", mathDots: 1, solveMs: 1000, hintsUsed: 0, solved: true },
      { handKey: "1,2,3,4", deckType: "classic_1_9", mathDots: 1, solveMs: 1000, hintsUsed: 0, solved: true },
      { handKey: "1,2,3,4", deckType: "classic_1_9", mathDots: 1, solveMs: 1000, hintsUsed: 0, solved: true },
      { handKey: "1,2,3,4", deckType: "classic_1_9", mathDots: 1, solveMs: 1000, hintsUsed: 0, solved: true },
      { handKey: "2,2,2,3", deckType: "classic_1_9", mathDots: 1, solveMs: 2000, hintsUsed: 1, solved: true },
      { handKey: "2,2,2,3", deckType: "classic_1_9", mathDots: 1, solveMs: 2000, hintsUsed: 1, solved: true },
      { handKey: "2,2,2,3", deckType: "classic_1_9", mathDots: 1, solveMs: 2000, hintsUsed: 1, solved: true },
      { handKey: "2,2,2,3", deckType: "classic_1_9", mathDots: 1, solveMs: 2000, hintsUsed: 1, solved: true },
      { handKey: "2,2,2,3", deckType: "classic_1_9", mathDots: 1, solveMs: 2000, hintsUsed: 1, solved: true },
    ]);
    assert.equal(summary.tiers[0]?.medianSolveMs, 1500);
    assert.equal(summary.hands[0]?.drift, "easier_than_math");
    assert.equal(summary.hands[1]?.drift, "harder_than_math");

    const rng = new SplitMix64(0n);
    assert.equal(rng.nextU64(), 16294208416658607535n);
  });
});
