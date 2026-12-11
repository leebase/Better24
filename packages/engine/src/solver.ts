import {
  ALL_OPS,
  EngineError,
  type Op,
  type Rational,
  TARGET_24,
  compareAscii,
  divRational,
  addRational,
  subRational,
  mulRational,
  equalRational,
  evalRationalOp,
  makeRational,
} from "./rational.ts";

export interface LeafNode {
  readonly kind: "leaf";
  readonly value: number;
}

export interface BinaryNode {
  readonly kind: "binary";
  readonly op: Op;
  readonly left: ExprNode;
  readonly right: ExprNode;
}

export type ExprNode = LeafNode | BinaryNode;

export function opPrecedence(op: Op): 1 | 2 {
  return op === "add" || op === "sub" ? 1 : 2;
}

export function nodePrecedence(node: ExprNode): 1 | 2 | 3 {
  return node.kind === "leaf" ? 3 : opPrecedence(node.op);
}

export function formatAst(node: ExprNode): string {
  if (node.kind === "leaf") {
    return node.value.toString();
  }
  const parentPrec = opPrecedence(node.op);
  let leftStr = formatAst(node.left);
  if (nodePrecedence(node.left) < parentPrec) {
    leftStr = `(${leftStr})`;
  }
  let rightStr = formatAst(node.right);
  if (node.right.kind === "binary" && nodePrecedence(node.right) <= parentPrec) {
    rightStr = `(${rightStr})`;
  }
  const opStr =
    node.op === "add"
      ? " + "
      : node.op === "sub"
        ? " - "
        : node.op === "mul"
          ? " * "
          : " / ";
  return `${leftStr}${opStr}${rightStr}`;
}

export function validateAndEvaluateAst(node: ExprNode): Rational {
  if (node.kind === "leaf") {
    return makeRational(BigInt(node.value), 1n);
  }
  const leftVal = validateAndEvaluateAst(node.left);
  const rightVal = validateAndEvaluateAst(node.right);
  return evalRationalOp(leftVal, node.op, rightVal);
}

interface NormResult {
  readonly value: Rational;
  readonly sign: -1 | 0 | 1;
  readonly key: string;
}

function collectAdditive(
  node: ExprNode,
  polarity: 1 | -1,
  out: Array<{ node: ExprNode; polarity: 1 | -1 }>,
): void {
  if (node.kind === "binary" && (node.op === "add" || node.op === "sub")) {
    collectAdditive(node.left, polarity, out);
    const rightPol: 1 | -1 = node.op === "add" ? polarity : (-polarity as 1 | -1);
    collectAdditive(node.right, rightPol, out);
  } else {
    out.push({ node, polarity });
  }
}

function collectMultiplicative(
  node: ExprNode,
  polarity: 1 | -1,
  out: Array<{ node: ExprNode; polarity: 1 | -1 }>,
): void {
  if (node.kind === "binary" && (node.op === "mul" || node.op === "div")) {
    collectMultiplicative(node.left, polarity, out);
    const rightPol: 1 | -1 = node.op === "mul" ? polarity : (-polarity as 1 | -1);
    collectMultiplicative(node.right, rightPol, out);
  } else {
    out.push({ node, polarity });
  }
}

function evalAlreadyValidated(node: ExprNode): Rational {
  if (node.kind === "leaf") {
    return makeRational(BigInt(node.value), 1n);
  }
  const l = evalAlreadyValidated(node.left);
  const r = evalAlreadyValidated(node.right);
  return evalRationalOp(l, node.op, r);
}

function formatS(pos: readonly string[], neg: readonly string[]): string {
  return `S([${pos.join(",")}]|[${neg.join(",")}])`;
}

function normalizeNode(node: ExprNode): NormResult {
  if (node.kind === "leaf") {
    const val = makeRational(BigInt(node.value), 1n);
    const sign: -1 | 0 | 1 = val.num > 0n ? 1 : val.num < 0n ? -1 : 0;
    return { value: val, sign, key: `L(${node.value.toString()})` };
  }

  const value = evalAlreadyValidated(node);

  if (node.op === "add" || node.op === "sub") {
    const boundary: Array<{ node: ExprNode; polarity: 1 | -1 }> = [];
    collectAdditive(node, 1, boundary);

    const posTerms: string[] = [];
    const negTerms: string[] = [];
    const posZero: string[] = [];
    const posNZ: string[] = [];
    const negNZ: string[] = [];

    for (const item of boundary) {
      const child = normalizeNode(item.node);
      if (child.sign === 0) {
        posTerms.push(child.key);
        posZero.push(child.key);
      } else {
        const eff = item.polarity * child.sign;
        if (eff === 1) {
          posTerms.push(child.key);
          posNZ.push(child.key);
        } else {
          negTerms.push(child.key);
          negNZ.push(child.key);
        }
      }
    }

    if (value.num > 0n) {
      posTerms.sort(compareAscii);
      negTerms.sort(compareAscii);
      return { value, sign: 1, key: formatS(posTerms, negTerms) };
    }
    if (value.num < 0n) {
      posTerms.sort(compareAscii);
      negTerms.sort(compareAscii);
      return { value, sign: -1, key: formatS(negTerms, posTerms) };
    }

    const p1 = [...posZero, ...posNZ].sort(compareAscii);
    const n1 = [...negNZ].sort(compareAscii);
    const k1 = formatS(p1, n1);

    const p2 = [...posZero, ...negNZ].sort(compareAscii);
    const n2 = [...posNZ].sort(compareAscii);
    const k2 = formatS(p2, n2);

    const key = compareAscii(k1, k2) <= 0 ? k1 : k2;
    return { value, sign: 0, key };
  }

  // Maximal multiplicative subtree (* / /)
  const boundary: Array<{ node: ExprNode; polarity: 1 | -1 }> = [];
  collectMultiplicative(node, 1, boundary);

  const numFactors: string[] = [];
  const denFactors: string[] = [];
  let negCount = 0;
  let hasZeroNumerator = false;

  for (const item of boundary) {
    const child = normalizeNode(item.node);
    if (item.polarity === 1) {
      numFactors.push(child.key);
      if (child.sign === 0) {
        hasZeroNumerator = true;
      }
    } else {
      denFactors.push(child.key);
    }
    if (child.sign === -1) {
      negCount++;
    }
  }

  numFactors.sort(compareAscii);
  denFactors.sort(compareAscii);

  const key = `P([${numFactors.join(",")}]|[${denFactors.join(",")}])`;
  const sign: -1 | 0 | 1 = hasZeroNumerator ? 0 : negCount % 2 === 0 ? 1 : -1;
  return { value, sign, key };
}

export function canonicalizeAst(node: ExprNode): {
  readonly value: Rational;
  readonly sign: -1 | 0 | 1;
  readonly canonicalKey: string;
} {
  // Validate the original binary tree FIRST before any canonicalization.
  const value = validateAndEvaluateAst(node);
  const norm = normalizeNode(node);
  const prefix = norm.sign === 1 ? "+" : norm.sign === -1 ? "-" : "0";
  return {
    value,
    sign: norm.sign,
    canonicalKey: `${prefix}:${norm.key}`,
  };
}

export interface SolutionSummary {
  readonly canonicalKey: string;
  readonly expr: string;
  readonly complexityScore: number;
  readonly hasFraction: boolean;
  readonly hasNegative: boolean;
  readonly usesDiv: boolean;
  readonly addMulOnly: boolean;
}

export type DifficultyDots = 1 | 2 | 3;

export interface HandAnalysis {
  readonly hand: readonly [number, number, number, number];
  readonly handKey: string;
  readonly solvable: boolean;
  readonly distinctSolutionCount: number;
  readonly requiresFraction: boolean | null;
  readonly requiresNegative: boolean | null;
  readonly addMulOnlySolvable: boolean;
  readonly minComplexityScore: number | null;
  readonly difficultyDots: DifficultyDots | null;
  readonly preferredSolution: SolutionSummary | null;
  readonly solutions: readonly SolutionSummary[];
}

export function validateHand(hand: readonly number[]): readonly [number, number, number, number] {
  if (!Array.isArray(hand) || hand.length !== 4) {
    throw new EngineError("INVALID_HAND");
  }
  for (let i = 0; i < 4; i++) {
    const v = hand[i];
    if (typeof v !== "number" || !Number.isInteger(v) || v < 1 || v > 24) {
      throw new EngineError("INVALID_HAND");
    }
  }
  return [hand[0]!, hand[1]!, hand[2]!, hand[3]!];
}

export function formatHandKey(hand: readonly [number, number, number, number]): string {
  const sorted = [hand[0], hand[1], hand[2], hand[3]].sort((a, b) => a - b);
  return `${sorted[0]},${sorted[1]},${sorted[2]},${sorted[3]}`;
}

interface DerivNode {
  readonly value: Rational;
  readonly hasFraction: boolean;
  readonly hasNegative: boolean;
  readonly usesDiv: boolean;
  readonly addMulOnly: boolean;
  readonly complexityScore: number;
  readonly isBinary: boolean;
  readonly op: Op | null;
  readonly left: DerivNode | null;
  readonly right: DerivNode | null;
  readonly leafValue: number;
}

function derivToExprNode(d: DerivNode): ExprNode {
  if (!d.isBinary || d.op === null || d.left === null || d.right === null) {
    return { kind: "leaf", value: d.leafValue };
  }
  return {
    kind: "binary",
    op: d.op,
    left: derivToExprNode(d.left),
    right: derivToExprNode(d.right),
  };
}

interface RankedSolution {
  readonly summary: SolutionSummary;
  readonly tree: ExprNode;
}

export function compareSolutionSummaries(a: SolutionSummary, b: SolutionSummary): number {
  if (a.complexityScore !== b.complexityScore) {
    return a.complexityScore - b.complexityScore;
  }
  if (a.hasFraction !== b.hasFraction) {
    return a.hasFraction ? 1 : -1;
  }
  if (a.hasNegative !== b.hasNegative) {
    return a.hasNegative ? 1 : -1;
  }
  if (a.usesDiv !== b.usesDiv) {
    return a.usesDiv ? 1 : -1;
  }
  return compareAscii(a.expr, b.expr);
}

function tryEvalDerivOp(left: DerivNode, op: Op, right: DerivNode): DerivNode | null {
  let value: Rational;
  try {
    switch (op) {
      case "add":
        value = addRational(left.value, right.value);
        break;
      case "sub":
        value = subRational(left.value, right.value);
        break;
      case "mul":
        value = mulRational(left.value, right.value);
        break;
      case "div":
        if (right.value.num === 0n) return null;
        value = divRational(left.value, right.value);
        break;
    }
  } catch (err) {
    if (err instanceof EngineError && (err.code === "DIV_BY_ZERO" || err.code === "OVERFLOW")) {
      return null;
    }
    throw err;
  }

  const hasFraction = left.hasFraction || right.hasFraction || value.den > 1n;
  const hasNegative = left.hasNegative || right.hasNegative || value.num < 0n;
  const usesDiv = left.usesDiv || right.usesDiv || op === "div";
  const addMulOnly = left.addMulOnly && right.addMulOnly && (op === "add" || op === "mul");

  let stepCost: number;
  if (op === "add" || op === "mul") {
    stepCost = 1;
  } else if (op === "sub") {
    stepCost = 2 + (value.num < 0n ? 4 : 0);
  } else {
    stepCost = 3 + (value.den > 1n ? 6 : 0);
  }
  const nestingPenalty = (op === "sub" || op === "div") && right.isBinary ? 2 : 0;
  const complexityScore = left.complexityScore + right.complexityScore + stepCost + nestingPenalty;

  return {
    value,
    hasFraction,
    hasNegative,
    usesDiv,
    addMulOnly,
    complexityScore,
    isBinary: true,
    op,
    left,
    right,
    leafValue: 0,
  };
}

export interface SolveInternalResult {
  readonly analysis: HandAnalysis;
  readonly preferredTree: ExprNode | null;
  readonly easyMediumTree: ExprNode | null;
  readonly easyMediumSummary: SolutionSummary | null;
}

export function solveHandInternal(rawHand: readonly number[]): SolveInternalResult {
  const hand = validateHand(rawHand);
  const handKey = formatHandKey(hand);

  // Bitmask DP over subsets 1..14; mask 15 is evaluated directly into solutions.
  const buckets: DerivNode[][] = Array.from({ length: 16 }, () => []);
  for (let i = 0; i < 4; i++) {
    const val = hand[i]!;
    buckets[1 << i]!.push({
      value: makeRational(BigInt(val), 1n),
      hasFraction: false,
      hasNegative: false,
      usesDiv: false,
      addMulOnly: true,
      complexityScore: 0,
      isBinary: false,
      op: null,
      left: null,
      right: null,
      leafValue: val,
    });
  }

  const buildMasksForPopcount = (popcount: number): number[] => {
    const res: number[] = [];
    for (let m = 1; m < 15; m++) {
      let c = 0;
      for (let b = 0; b < 4; b++) {
        if ((m & (1 << b)) !== 0) c++;
      }
      if (c === popcount) res.push(m);
    }
    return res;
  };

  for (const pop of [2, 3]) {
    for (const mask of buildMasksForPopcount(pop)) {
      const target = buckets[mask]!;
      for (let leftMask = (mask - 1) & mask; leftMask > 0; leftMask = (leftMask - 1) & mask) {
        const rightMask = mask ^ leftMask;
        const leftList = buckets[leftMask]!;
        const rightList = buckets[rightMask]!;
        for (const l of leftList) {
          for (const r of rightList) {
            for (const op of ALL_OPS) {
              const node = tryEvalDerivOp(l, op, r);
              if (node !== null) {
                target.push(node);
              }
            }
          }
        }
      }
    }
  }

  let anySolution = false;
  let requiresFraction = true;
  let requiresNegative = true;
  let addMulOnlySolvable = false;
  let minComplexityScore = Number.POSITIVE_INFINITY;

  const byCanonicalKey = new Map<string, RankedSolution>();
  let bestAddMul: RankedSolution | null = null;
  let bestNoFrac: RankedSolution | null = null;
  let bestOverall: RankedSolution | null = null;

  for (let leftMask = 1; leftMask < 15; leftMask++) {
    const rightMask = 15 ^ leftMask;
    const leftList = buckets[leftMask]!;
    const rightList = buckets[rightMask]!;
    for (const l of leftList) {
      for (const r of rightList) {
        for (const op of ALL_OPS) {
          const node = tryEvalDerivOp(l, op, r);
          if (node === null || !equalRational(node.value, TARGET_24)) {
            continue;
          }
          anySolution = true;
          if (!node.hasFraction) requiresFraction = false;
          if (!node.hasNegative) requiresNegative = false;
          if (node.addMulOnly) addMulOnlySolvable = true;
          if (node.complexityScore < minComplexityScore) {
            minComplexityScore = node.complexityScore;
          }

          const tree = derivToExprNode(node);
          const expr = formatAst(tree);
          const canonicalKey = canonicalizeAst(tree).canonicalKey;
          const summary: SolutionSummary = {
            canonicalKey,
            expr,
            complexityScore: node.complexityScore,
            hasFraction: node.hasFraction,
            hasNegative: node.hasNegative,
            usesDiv: node.usesDiv,
            addMulOnly: node.addMulOnly,
          };
          const ranked: RankedSolution = { summary, tree };

          const existing = byCanonicalKey.get(canonicalKey);
          if (existing === undefined || compareSolutionSummaries(summary, existing.summary) < 0) {
            byCanonicalKey.set(canonicalKey, ranked);
          }

          if (bestOverall === null || compareSolutionSummaries(summary, bestOverall.summary) < 0) {
            bestOverall = ranked;
          }
          if (
            summary.addMulOnly &&
            (bestAddMul === null || compareSolutionSummaries(summary, bestAddMul.summary) < 0)
          ) {
            bestAddMul = ranked;
          }
          if (
            !summary.hasFraction &&
            (bestNoFrac === null || compareSolutionSummaries(summary, bestNoFrac.summary) < 0)
          ) {
            bestNoFrac = ranked;
          }
        }
      }
    }
  }

  if (!anySolution || bestOverall === null) {
    return {
      analysis: {
        hand,
        handKey,
        solvable: false,
        distinctSolutionCount: 0,
        requiresFraction: null,
        requiresNegative: null,
        addMulOnlySolvable: false,
        minComplexityScore: null,
        difficultyDots: null,
        preferredSolution: null,
        solutions: [],
      },
      preferredTree: null,
      easyMediumTree: null,
      easyMediumSummary: null,
    };
  }

  const solutions = Array.from(byCanonicalKey.values())
    .map((item) => item.summary)
    .sort((a, b) => compareAscii(a.canonicalKey, b.canonicalKey));

  const distinctSolutionCount = solutions.length;

  let difficultyDots: DifficultyDots;
  if (
    requiresFraction ||
    requiresNegative ||
    (distinctSolutionCount === 1 && minComplexityScore >= 7) ||
    minComplexityScore >= 9
  ) {
    difficultyDots = 3;
  } else if (addMulOnlySolvable || (distinctSolutionCount >= 5 && minComplexityScore <= 5)) {
    difficultyDots = 1;
  } else {
    difficultyDots = 2;
  }

  const easyMedium = bestAddMul ?? bestNoFrac ?? bestOverall;

  return {
    analysis: {
      hand,
      handKey,
      solvable: true,
      distinctSolutionCount,
      requiresFraction,
      requiresNegative,
      addMulOnlySolvable,
      minComplexityScore,
      difficultyDots,
      preferredSolution: bestOverall.summary,
      solutions,
    },
    preferredTree: bestOverall.tree,
    easyMediumTree: easyMedium.tree,
    easyMediumSummary: easyMedium.summary,
  };
}

export function solveHand(hand: readonly number[]): HandAnalysis {
  return solveHandInternal(hand).analysis;
}
