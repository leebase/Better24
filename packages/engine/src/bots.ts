import { EngineError, type Op } from "./rational.ts";
import { SplitMix64 } from "./rng.ts";
import {
  type DifficultyDots,
  type ExprNode,
  type SolutionSummary,
  solveHandInternal,
  validateHand,
} from "./solver.ts";

export type BotSkillLevel = "easy" | "medium" | "hard" | "master";

export interface ExecutionStep {
  readonly leftTileId: number;
  readonly op: Op;
  readonly rightTileId: number;
}

export interface BotDecision {
  readonly willSolve: boolean;
  readonly claimTimeMs: number;
  readonly solveDurationMs: number;
  readonly chosenSolution: SolutionSummary | null;
  readonly executionSteps: readonly ExecutionStep[];
}

interface BotTableEntry {
  readonly basePct: number;
  readonly fracPct: number;
  readonly claimMin: number;
  readonly claimMax: number;
  readonly solveMin: number;
  readonly solveMax: number;
}

const BOT_TABLE: Record<BotSkillLevel, Record<DifficultyDots, BotTableEntry>> = {
  easy: {
    1: { basePct: 85, fracPct: 85, claimMin: 7000, claimMax: 13000, solveMin: 2500, solveMax: 4500 },
    2: { basePct: 60, fracPct: 60, claimMin: 10000, claimMax: 18000, solveMin: 3500, solveMax: 6000 },
    3: { basePct: 30, fracPct: 15, claimMin: 14000, claimMax: 24000, solveMin: 4500, solveMax: 7500 },
  },
  medium: {
    1: { basePct: 95, fracPct: 95, claimMin: 4500, claimMax: 8500, solveMin: 1800, solveMax: 3200 },
    2: { basePct: 80, fracPct: 80, claimMin: 6500, claimMax: 12500, solveMin: 2400, solveMax: 4200 },
    3: { basePct: 55, fracPct: 35, claimMin: 9500, claimMax: 16500, solveMin: 3200, solveMax: 5500 },
  },
  hard: {
    1: { basePct: 99, fracPct: 99, claimMin: 2800, claimMax: 5200, solveMin: 1200, solveMax: 2200 },
    2: { basePct: 92, fracPct: 92, claimMin: 4000, claimMax: 7500, solveMin: 1600, solveMax: 2800 },
    3: { basePct: 80, fracPct: 70, claimMin: 5500, claimMax: 10500, solveMin: 2200, solveMax: 3800 },
  },
  master: {
    1: { basePct: 100, fracPct: 100, claimMin: 1600, claimMax: 3000, solveMin: 800, solveMax: 1400 },
    2: { basePct: 98, fracPct: 98, claimMin: 2200, claimMax: 4200, solveMin: 1000, solveMax: 1800 },
    3: { basePct: 95, fracPct: 92, claimMin: 3000, claimMax: 5800, solveMin: 1400, solveMax: 2400 },
  },
};

export function isValidSkillLevel(value: unknown): value is BotSkillLevel {
  return value === "easy" || value === "medium" || value === "hard" || value === "master";
}

function buildExecutionSteps(
  hand: readonly [number, number, number, number],
  tree: ExprNode,
): ExecutionStep[] {
  const used = [false, false, false, false];
  const steps: ExecutionStep[] = [];
  let nextTileId = 4;

  function visit(node: ExprNode): number {
    if (node.kind === "leaf") {
      for (let i = 0; i < 4; i++) {
        if (!used[i] && hand[i] === node.value) {
          used[i] = true;
          return i;
        }
      }
      throw new EngineError("INVALID_ARGUMENT", "Solution leaves do not match hand");
    }
    const leftTileId = visit(node.left);
    const rightTileId = visit(node.right);
    steps.push({ leftTileId, op: node.op, rightTileId });
    const id = nextTileId;
    nextTileId++;
    return id;
  }

  visit(tree);
  return steps;
}

export function simulateBotDecision(
  seed: bigint | number | string,
  rawHand: readonly number[],
  skillLevel: BotSkillLevel,
): BotDecision {
  if (!isValidSkillLevel(skillLevel)) {
    throw new EngineError("INVALID_ARGUMENT", "Invalid bot skillLevel");
  }
  const hand = validateHand(rawHand);
  const solved = solveHandInternal(hand);
  const analysis = solved.analysis;

  // Rule 0: Unsolvable hand consumes 0 RNG draws
  if (
    !analysis.solvable ||
    analysis.difficultyDots === null ||
    analysis.preferredSolution === null ||
    solved.preferredTree === null
  ) {
    return {
      willSolve: false,
      claimTimeMs: 0,
      solveDurationMs: 0,
      chosenSolution: null,
      executionSteps: [],
    };
  }

  const rng = new SplitMix64(seed);
  const entry = BOT_TABLE[skillLevel][analysis.difficultyDots];
  const effectivePct = analysis.requiresFraction ? entry.fracPct : entry.basePct;

  // 1. roll = nextBelow(100)
  const roll = Number(rng.nextBelow(100n));
  const willSolve = roll < effectivePct;
  if (!willSolve) {
    return {
      willSolve: false,
      claimTimeMs: 0,
      solveDurationMs: 0,
      chosenSolution: null,
      executionSteps: [],
    };
  }

  // 2. claimTimeMs and 3. solveDurationMs
  const claimSpan = BigInt(entry.claimMax - entry.claimMin + 1);
  const claimTimeMs = entry.claimMin + Number(rng.nextBelow(claimSpan));

  const solveSpan = BigInt(entry.solveMax - entry.solveMin + 1);
  const solveDurationMs = entry.solveMin + Number(rng.nextBelow(solveSpan));

  const isEasyOrMedium = skillLevel === "easy" || skillLevel === "medium";
  const chosenSolution = isEasyOrMedium
    ? (solved.easyMediumSummary ?? analysis.preferredSolution)
    : analysis.preferredSolution;
  const chosenTree = isEasyOrMedium
    ? (solved.easyMediumTree ?? solved.preferredTree)
    : solved.preferredTree;

  const executionSteps = buildExecutionSteps(hand, chosenTree);

  return {
    willSolve: true,
    claimTimeMs,
    solveDurationMs,
    chosenSolution,
    executionSteps,
  };
}
