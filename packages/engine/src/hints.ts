import {
  EngineError,
  type Op,
  type Rational,
  evalRationalOp,
  formatRationalDisplay,
  makeRational,
} from "./rational.ts";
import { parseNormalizedExpr } from "./parser.ts";
import { type BinaryNode, type ExprNode, type HandAnalysis } from "./solver.ts";

export type HintTier = 1 | 2 | 3;

export type HintResult =
  | {
      readonly solvable: false;
      readonly tier: HintTier;
      readonly kind: "unsolvable";
      readonly message: "No solution exists for this hand.";
    }
  | {
      readonly solvable: true;
      readonly tier: 1;
      readonly kind: "last_step_op";
      readonly op: Op;
      readonly message: string;
    }
  | {
      readonly solvable: true;
      readonly tier: 2;
      readonly kind: "first_step";
      readonly left: Rational;
      readonly op: Op;
      readonly right: Rational;
      readonly result: Rational;
      readonly message: string;
    }
  | {
      readonly solvable: true;
      readonly tier: 3;
      readonly kind: "full_solution";
      readonly expr: string;
      readonly distinctSolutionCount: number;
      readonly message: string;
    };

function opLabel(op: Op): string {
  switch (op) {
    case "add":
      return "addition (+)";
    case "sub":
      return "subtraction (\u2212)";
    case "mul":
      return "multiplication (\u00d7)";
    case "div":
      return "division (\u00f7)";
  }
}

function opGlyph(op: Op): string {
  switch (op) {
    case "add":
      return "+";
    case "sub":
      return "\u2212";
    case "mul":
      return "\u00d7";
    case "div":
      return "\u00f7";
  }
}

function findFirstPostorderBinaryNode(node: ExprNode): BinaryNode | null {
  if (node.kind === "leaf") {
    return null;
  }
  const leftFound = findFirstPostorderBinaryNode(node.left);
  if (leftFound !== null) {
    return leftFound;
  }
  const rightFound = findFirstPostorderBinaryNode(node.right);
  if (rightFound !== null) {
    return rightFound;
  }
  return node;
}

export function getHint(handAnalysis: HandAnalysis, tier: HintTier): HintResult {
  if (tier !== 1 && tier !== 2 && tier !== 3) {
    throw new EngineError("INVALID_ARGUMENT", "Hint tier must be 1, 2, or 3");
  }
  if (!handAnalysis.solvable || handAnalysis.preferredSolution === null) {
    return {
      solvable: false,
      tier,
      kind: "unsolvable",
      message: "No solution exists for this hand.",
    };
  }

  const preferred = handAnalysis.preferredSolution;
  const tree = parseNormalizedExpr(preferred.expr);
  if (tree.kind !== "binary") {
    throw new EngineError("INVALID_ARGUMENT", "Preferred solution must be a binary expression");
  }

  if (tier === 1) {
    return {
      solvable: true,
      tier: 1,
      kind: "last_step_op",
      op: tree.op,
      message: `Final step uses ${opLabel(tree.op)}`,
    };
  }

  if (tier === 2) {
    const firstNode = findFirstPostorderBinaryNode(tree);
    if (
      firstNode === null ||
      firstNode.left.kind !== "leaf" ||
      firstNode.right.kind !== "leaf"
    ) {
      throw new EngineError("INVALID_ARGUMENT", "First postorder binary node must have leaf operands");
    }
    const leftVal = makeRational(BigInt(firstNode.left.value), 1n);
    const rightVal = makeRational(BigInt(firstNode.right.value), 1n);
    const result = evalRationalOp(leftVal, firstNode.op, rightVal);
    return {
      solvable: true,
      tier: 2,
      kind: "first_step",
      left: leftVal,
      op: firstNode.op,
      right: rightVal,
      result,
      message: `Try combining ${formatRationalDisplay(leftVal)} ${opGlyph(firstNode.op)} ${formatRationalDisplay(rightVal)} = ${formatRationalDisplay(result)}`,
    };
  }

  const count = handAnalysis.distinctSolutionCount;
  const noun = count === 1 ? "solution" : "solutions";
  return {
    solvable: true,
    tier: 3,
    kind: "full_solution",
    expr: preferred.expr,
    distinctSolutionCount: count,
    message: `${preferred.expr} = 24 (${count} distinct ${noun})`,
  };
}
