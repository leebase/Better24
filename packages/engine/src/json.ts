import { type BotDecision, type ExecutionStep } from "./bots.ts";
import {
  type ClassicDealtHand,
  type ClassicSlot,
  type DeckDealResult,
  type PlayingCard,
  type PlayingCardDealtHand,
} from "./decks.ts";
import { type HintResult } from "./hints.ts";
import { type VerifyResult } from "./parser.ts";
import { type Rational } from "./rational.ts";
import { type HistoryEntry, type ReducerState, type Tile } from "./reducer.ts";
import { type HandAnalysis, type SolutionSummary } from "./solver.ts";
import {
  type HandSummary,
  type SolveRate,
  type TelemetrySummary,
  type TierSummary,
} from "./telemetry.ts";

function jsonString(s: string): string {
  return JSON.stringify(s);
}

function jsonBool(b: boolean): string {
  return b ? "true" : "false";
}

function jsonInt(n: number): string {
  return Math.trunc(n).toString();
}

function jsonNullableInt(n: number | null): string {
  return n === null ? "null" : jsonInt(n);
}

function jsonNullableBool(b: boolean | null): string {
  return b === null ? "null" : jsonBool(b);
}

export function serializeRational(r: Rational): string {
  return `{"num":${jsonString(r.num.toString())},"den":${jsonString(r.den.toString())}}`;
}

export function serializeSolutionSummary(s: SolutionSummary): string {
  return (
    `{"canonicalKey":${jsonString(s.canonicalKey)},` +
    `"expr":${jsonString(s.expr)},` +
    `"complexityScore":${jsonInt(s.complexityScore)},` +
    `"hasFraction":${jsonBool(s.hasFraction)},` +
    `"hasNegative":${jsonBool(s.hasNegative)},` +
    `"usesDiv":${jsonBool(s.usesDiv)},` +
    `"addMulOnly":${jsonBool(s.addMulOnly)}}`
  );
}

export function serializeHandAnalysis(a: HandAnalysis): string {
  const handJson = `[${a.hand.map(jsonInt).join(",")}]`;
  const prefJson = a.preferredSolution === null ? "null" : serializeSolutionSummary(a.preferredSolution);
  const solsJson = `[${a.solutions.map(serializeSolutionSummary).join(",")}]`;
  return (
    `{"hand":${handJson},` +
    `"handKey":${jsonString(a.handKey)},` +
    `"solvable":${jsonBool(a.solvable)},` +
    `"distinctSolutionCount":${jsonInt(a.distinctSolutionCount)},` +
    `"requiresFraction":${jsonNullableBool(a.requiresFraction)},` +
    `"requiresNegative":${jsonNullableBool(a.requiresNegative)},` +
    `"addMulOnlySolvable":${jsonBool(a.addMulOnlySolvable)},` +
    `"minComplexityScore":${jsonNullableInt(a.minComplexityScore)},` +
    `"difficultyDots":${jsonNullableInt(a.difficultyDots)},` +
    `"preferredSolution":${prefJson},` +
    `"solutions":${solsJson}}`
  );
}

export function serializeTile(t: Tile): string {
  return (
    `{"id":${jsonInt(t.id)},` +
    `"value":${serializeRational(t.value)},` +
    `"expr":${jsonString(t.expr)},` +
    `"prec":${jsonInt(t.prec)},` +
    `"isDerived":${jsonBool(t.isDerived)}}`
  );
}

export function serializeHistoryEntry(h: HistoryEntry): string {
  const prevJson = `[${h.previousTiles.map(serializeTile).join(",")}]`;
  return (
    `{"leftTileId":${jsonInt(h.leftTileId)},` +
    `"rightTileId":${jsonInt(h.rightTileId)},` +
    `"op":${jsonString(h.op)},` +
    `"resultTile":${serializeTile(h.resultTile)},` +
    `"previousTiles":${prevJson}}`
  );
}

export function serializeReducerState(s: ReducerState): string {
  const tilesJson = `[${s.tiles.map(serializeTile).join(",")}]`;
  const histJson = `[${s.history.map(serializeHistoryEntry).join(",")}]`;
  return (
    `{"tiles":${tilesJson},` +
    `"nextTileId":${jsonInt(s.nextTileId)},` +
    `"history":${histJson},` +
    `"revision":${jsonInt(s.revision)},` +
    `"status":${jsonString(s.status)}}`
  );
}

export function serializeVerifyResult(v: VerifyResult): string {
  return (
    `{"ok":true,` +
    `"value":${serializeRational(v.value)},` +
    `"equals24":${jsonBool(v.equals24)},` +
    `"canonicalKey":${jsonString(v.canonicalKey)},` +
    `"normalizedExpr":${jsonString(v.normalizedExpr)}}`
  );
}

export function serializeHint(h: HintResult): string {
  if (!h.solvable) {
    return (
      `{"solvable":false,` +
      `"tier":${jsonInt(h.tier)},` +
      `"kind":${jsonString(h.kind)},` +
      `"message":${jsonString(h.message)}}`
    );
  }
  if (h.kind === "last_step_op") {
    return (
      `{"solvable":true,` +
      `"tier":1,` +
      `"kind":"last_step_op",` +
      `"op":${jsonString(h.op)},` +
      `"message":${jsonString(h.message)}}`
    );
  }
  if (h.kind === "first_step") {
    return (
      `{"solvable":true,` +
      `"tier":2,` +
      `"kind":"first_step",` +
      `"left":${serializeRational(h.left)},` +
      `"op":${jsonString(h.op)},` +
      `"right":${serializeRational(h.right)},` +
      `"result":${serializeRational(h.result)},` +
      `"message":${jsonString(h.message)}}`
    );
  }
  return (
    `{"solvable":true,` +
    `"tier":3,` +
    `"kind":"full_solution",` +
    `"expr":${jsonString(h.expr)},` +
    `"distinctSolutionCount":${jsonInt(h.distinctSolutionCount)},` +
    `"message":${jsonString(h.message)}}`
  );
}

function serializeClassicSlot(s: ClassicSlot): string {
  return (
    `{"value":${jsonInt(s.value)},` +
    `"redHighlight":${jsonBool(s.redHighlight)},` +
    `"rotationDeg":${jsonInt(s.rotationDeg)}}`
  );
}

export function serializeClassicDealtHand(h: ClassicDealtHand): string {
  const handJson = `[${h.hand.map(jsonInt).join(",")}]`;
  const slotsJson = `[${h.slots.map(serializeClassicSlot).join(",")}]`;
  return (
    `{"hand":${handJson},` +
    `"handKey":${jsonString(h.handKey)},` +
    `"slots":${slotsJson},` +
    `"analysis":${serializeHandAnalysis(h.analysis)}}`
  );
}

export function serializeClassicDealResult(res: DeckDealResult<ClassicDealtHand>): string {
  const handsJson = `[${res.hands.map(serializeClassicDealtHand).join(",")}]`;
  return `{"hands":${handsJson},"exhausted":${jsonBool(res.exhausted)}}`;
}

function serializePlayingCard(c: PlayingCard): string {
  return `{"id":${jsonString(c.id)},"rank":${jsonInt(c.rank)},"suit":${jsonString(c.suit)}}`;
}

export function serializePlayingCardDealtHand(h: PlayingCardDealtHand): string {
  const cardsJson = `[${h.cards.map(serializePlayingCard).join(",")}]`;
  const handJson = `[${h.hand.map(jsonInt).join(",")}]`;
  return (
    `{"cards":${cardsJson},` +
    `"hand":${handJson},` +
    `"handKey":${jsonString(h.handKey)},` +
    `"analysis":${serializeHandAnalysis(h.analysis)}}`
  );
}

export function serializePlayingCardDealResult(res: DeckDealResult<PlayingCardDealtHand>): string {
  const handsJson = `[${res.hands.map(serializePlayingCardDealtHand).join(",")}]`;
  return `{"hands":${handsJson},"exhausted":${jsonBool(res.exhausted)}}`;
}

function serializeExecutionStep(step: ExecutionStep): string {
  return (
    `{"leftTileId":${jsonInt(step.leftTileId)},` +
    `"op":${jsonString(step.op)},` +
    `"rightTileId":${jsonInt(step.rightTileId)}}`
  );
}

export function serializeBotDecision(b: BotDecision): string {
  const chosenJson =
    b.chosenSolution === null ? "null" : serializeSolutionSummary(b.chosenSolution);
  const stepsJson = `[${b.executionSteps.map(serializeExecutionStep).join(",")}]`;
  return (
    `{"willSolve":${jsonBool(b.willSolve)},` +
    `"claimTimeMs":${jsonInt(b.claimTimeMs)},` +
    `"solveDurationMs":${jsonInt(b.solveDurationMs)},` +
    `"chosenSolution":${chosenJson},` +
    `"executionSteps":${stepsJson}}`
  );
}

function serializeSolveRate(sr: SolveRate): string {
  return `{"solved":${jsonInt(sr.solved)},"attempts":${jsonInt(sr.attempts)}}`;
}

function serializeTierSummary(t: TierSummary): string {
  return (
    `{"deckType":${jsonString(t.deckType)},` +
    `"mathDots":${jsonInt(t.mathDots)},` +
    `"attempts":${jsonInt(t.attempts)},` +
    `"solvedCount":${jsonInt(t.solvedCount)},` +
    `"solveRate":${serializeSolveRate(t.solveRate)},` +
    `"medianSolveMs":${jsonNullableInt(t.medianSolveMs)}}`
  );
}

function serializeHandSummary(h: HandSummary): string {
  return (
    `{"deckType":${jsonString(h.deckType)},` +
    `"mathDots":${jsonInt(h.mathDots)},` +
    `"handKey":${jsonString(h.handKey)},` +
    `"attempts":${jsonInt(h.attempts)},` +
    `"solvedCount":${jsonInt(h.solvedCount)},` +
    `"solveRate":${serializeSolveRate(h.solveRate)},` +
    `"medianSolveMs":${jsonNullableInt(h.medianSolveMs)},` +
    `"drift":${jsonString(h.drift)}}`
  );
}

export function serializeTelemetrySummary(t: TelemetrySummary): string {
  const tiersJson = `[${t.tiers.map(serializeTierSummary).join(",")}]`;
  const handsJson = `[${t.hands.map(serializeHandSummary).join(",")}]`;
  return `{"tiers":${tiersJson},"hands":${handsJson}}`;
}

export function serializeError(code: string): string {
  return `{"ok":false,"error":${jsonString(code)}}`;
}
