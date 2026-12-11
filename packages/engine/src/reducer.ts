import {
  EngineError,
  type Op,
  type Rational,
  TARGET_24,
  equalRational,
  evalRationalOp,
  isValidOp,
  makeRational,
} from "./rational.ts";
import { validateHand } from "./solver.ts";

export interface Tile {
  readonly id: number;
  readonly value: Rational;
  readonly expr: string;
  readonly prec: 1 | 2 | 3;
  readonly isDerived: boolean;
}

export interface HistoryEntry {
  readonly leftTileId: number;
  readonly rightTileId: number;
  readonly op: Op;
  readonly resultTile: Tile;
  readonly previousTiles: readonly Tile[];
}

export type ReducerStatus = "in_progress" | "solved" | "dead_end";

export interface ReducerState {
  readonly tiles: readonly Tile[];
  readonly nextTileId: number;
  readonly history: readonly HistoryEntry[];
  readonly revision: number;
  readonly status: ReducerStatus;
}

function computeStatus(tiles: readonly Tile[]): ReducerStatus {
  if (tiles.length === 1) {
    return equalRational(tiles[0]!.value, TARGET_24) ? "solved" : "dead_end";
  }
  return "in_progress";
}

export function createReducerState(rawHand: readonly number[]): ReducerState {
  const hand = validateHand(rawHand);
  const tiles: Tile[] = hand.map((val, idx) => ({
    id: idx,
    value: makeRational(BigInt(val), 1n),
    expr: val.toString(),
    prec: 3,
    isDerived: false,
  }));
  return {
    tiles,
    nextTileId: 4,
    history: [],
    revision: 0,
    status: "in_progress",
  };
}

export function applyStep(
  state: ReducerState,
  leftTileId: number,
  op: Op | string,
  rightTileId: number,
): ReducerState {
  // 1. INVALID_OP
  if (!isValidOp(op)) {
    throw new EngineError("INVALID_OP");
  }
  // 2. TERMINAL_STATE
  if (state.tiles.length < 2) {
    throw new EngineError("TERMINAL_STATE");
  }
  // 3. SAME_TILE
  if (leftTileId === rightTileId) {
    throw new EngineError("SAME_TILE");
  }
  // 4. UNKNOWN_TILE
  const leftIndex = state.tiles.findIndex((t) => t.id === leftTileId);
  const rightIndex = state.tiles.findIndex((t) => t.id === rightTileId);
  if (leftIndex === -1 || rightIndex === -1) {
    throw new EngineError("UNKNOWN_TILE");
  }

  const left = state.tiles[leftIndex]!;
  const right = state.tiles[rightIndex]!;

  // 5. Rational arithmetic errors (DIV_BY_ZERO, OVERFLOW)
  const value = evalRationalOp(left.value, op, right.value);

  const parentPrec: 1 | 2 = op === "add" || op === "sub" ? 1 : 2;
  const leftExpr = left.prec < parentPrec ? `(${left.expr})` : left.expr;
  const rightExpr = right.isDerived && right.prec <= parentPrec ? `(${right.expr})` : right.expr;
  const opStr =
    op === "add" ? " + " : op === "sub" ? " - " : op === "mul" ? " * " : " / ";

  const resultTile: Tile = {
    id: state.nextTileId,
    value,
    expr: `${leftExpr}${opStr}${rightExpr}`,
    prec: parentPrec,
    isDerived: true,
  };

  const insertIndex = Math.min(leftIndex, rightIndex);
  const nextTiles: Tile[] = [];
  for (let i = 0; i < state.tiles.length; i++) {
    if (i === insertIndex) {
      nextTiles.push(resultTile);
    }
    if (i !== leftIndex && i !== rightIndex) {
      nextTiles.push(state.tiles[i]!);
    }
  }

  const entry: HistoryEntry = {
    leftTileId,
    rightTileId,
    op,
    resultTile,
    previousTiles: state.tiles,
  };

  return {
    tiles: nextTiles,
    nextTileId: state.nextTileId + 1,
    history: [...state.history, entry],
    revision: state.revision + 1,
    status: computeStatus(nextTiles),
  };
}

export function undoStep(state: ReducerState): ReducerState {
  if (state.history.length === 0) {
    return state;
  }
  const last = state.history[state.history.length - 1]!;
  const nextHistory = state.history.slice(0, state.history.length - 1);
  return {
    tiles: last.previousTiles,
    nextTileId: state.nextTileId - 1,
    history: nextHistory,
    revision: state.revision + 1,
    status: computeStatus(last.previousTiles),
  };
}

export function resetReducerState(state: ReducerState): ReducerState {
  const initialTiles =
    state.history.length > 0 ? state.history[0]!.previousTiles : state.tiles;
  return {
    tiles: initialTiles,
    nextTileId: 4,
    history: [],
    revision: state.revision + 1,
    status: "in_progress",
  };
}
