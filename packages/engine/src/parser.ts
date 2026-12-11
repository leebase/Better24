import {
  EngineError,
  type Op,
  type Rational,
  TARGET_24,
  compareAscii,
  equalRational,
} from "./rational.ts";
import {
  type ExprNode,
  canonicalizeAst,
  formatAst,
  validateHand,
} from "./solver.ts";

type Token =
  | { readonly kind: "int"; readonly text: string }
  | { readonly kind: "op"; readonly op: Op }
  | { readonly kind: "lparen" }
  | { readonly kind: "rparen" };

type ParsedAst =
  | { readonly kind: "leaf"; readonly text: string }
  | { readonly kind: "binary"; readonly op: Op; readonly left: ParsedAst; readonly right: ParsedAst };

const utf8Encoder = new TextEncoder();

function tokenize(input: string): Token[] {
  const tokens: Token[] = [];
  let i = 0;
  const n = input.length;

  while (i < n) {
    const ch = input[i]!;
    const code = input.charCodeAt(i);

    if (code === 0x20) {
      i++;
      continue;
    }

    if (code >= 0x30 && code <= 0x39) {
      const start = i;
      while (i < n) {
        const d = input.charCodeAt(i);
        if (d < 0x30 || d > 0x39) break;
        i++;
      }
      const digits = input.slice(start, i);
      if (digits.length > 1 && digits.charCodeAt(0) === 0x30) {
        throw new EngineError("SYNTAX_ERROR");
      }
      tokens.push({ kind: "int", text: digits });
      continue;
    }

    if (ch === "(") {
      tokens.push({ kind: "lparen" });
      i++;
    } else if (ch === ")") {
      tokens.push({ kind: "rparen" });
      i++;
    } else if (ch === "+") {
      tokens.push({ kind: "op", op: "add" });
      i++;
    } else if (ch === "-" || ch === "\u2212") {
      tokens.push({ kind: "op", op: "sub" });
      i++;
    } else if (ch === "*" || ch === "\u00d7") {
      tokens.push({ kind: "op", op: "mul" });
      i++;
    } else if (ch === "/" || ch === "\u00f7") {
      tokens.push({ kind: "op", op: "div" });
      i++;
    } else {
      throw new EngineError("SYNTAX_ERROR");
    }
  }

  return tokens;
}

function parseTokens(tokens: readonly Token[]): { readonly ast: ParsedAst; readonly leafTexts: string[] } {
  let pos = 0;
  const leafTexts: string[] = [];

  function peek(): Token | undefined {
    return tokens[pos];
  }

  function parseExpr(): ParsedAst {
    let left = parseTerm();
    while (true) {
      const tok = peek();
      if (tok !== undefined && tok.kind === "op" && (tok.op === "add" || tok.op === "sub")) {
        pos++;
        const right = parseTerm();
        left = { kind: "binary", op: tok.op, left, right };
      } else {
        break;
      }
    }
    return left;
  }

  function parseTerm(): ParsedAst {
    let left = parseFactor();
    while (true) {
      const tok = peek();
      if (tok !== undefined && tok.kind === "op" && (tok.op === "mul" || tok.op === "div")) {
        pos++;
        const right = parseFactor();
        left = { kind: "binary", op: tok.op, left, right };
      } else {
        break;
      }
    }
    return left;
  }

  function parseFactor(): ParsedAst {
    const tok = peek();
    if (tok === undefined) {
      throw new EngineError("SYNTAX_ERROR");
    }
    if (tok.kind === "int") {
      pos++;
      leafTexts.push(tok.text);
      return { kind: "leaf", text: tok.text };
    }
    if (tok.kind === "lparen") {
      pos++;
      const inner = parseExpr();
      const closing = peek();
      if (closing === undefined || closing.kind !== "rparen") {
        throw new EngineError("SYNTAX_ERROR");
      }
      pos++;
      return inner;
    }
    throw new EngineError("SYNTAX_ERROR");
  }

  const ast = parseExpr();
  if (pos !== tokens.length) {
    throw new EngineError("SYNTAX_ERROR");
  }
  return { ast, leafTexts };
}

function toExprNode(parsed: ParsedAst): ExprNode {
  if (parsed.kind === "leaf") {
    return { kind: "leaf", value: Number.parseInt(parsed.text, 10) };
  }
  return {
    kind: "binary",
    op: parsed.op,
    left: toExprNode(parsed.left),
    right: toExprNode(parsed.right),
  };
}

export function parseNormalizedExpr(input: string): ExprNode {
  const tokens = tokenize(input);
  const { ast } = parseTokens(tokens);
  return toExprNode(ast);
}

export interface VerifyResult {
  readonly ok: true;
  readonly value: Rational;
  readonly equals24: boolean;
  readonly canonicalKey: string;
  readonly normalizedExpr: string;
}

export function verifyExpression(rawHand: readonly number[], input: string): VerifyResult {
  // 1. INVALID_HAND
  const hand = validateHand(rawHand);

  // 2. INPUT_TOO_LONG (128 UTF-8 bytes)
  if (utf8Encoder.encode(input).length > 128) {
    throw new EngineError("INPUT_TOO_LONG");
  }

  // 3. EMPTY_INPUT (empty or ASCII spaces U+0020 only)
  let onlySpaces = true;
  for (let i = 0; i < input.length; i++) {
    if (input.charCodeAt(i) !== 0x20) {
      onlySpaces = false;
      break;
    }
  }
  if (onlySpaces) {
    throw new EngineError("EMPTY_INPUT");
  }

  // 4. SYNTAX_ERROR
  const tokens = tokenize(input);
  const { ast, leafTexts } = parseTokens(tokens);

  // 5. WRONG_NUMBERS (checked via canonical decimal strings BEFORE integer conversion)
  if (leafTexts.length !== 4) {
    throw new EngineError("WRONG_NUMBERS");
  }
  const sortedLeaves = [...leafTexts].sort(compareAscii);
  const sortedHand = hand.map((n) => n.toString()).sort(compareAscii);
  for (let i = 0; i < 4; i++) {
    if (sortedLeaves[i] !== sortedHand[i]) {
      throw new EngineError("WRONG_NUMBERS");
    }
  }

  // 6. Arithmetic evaluation (DIV_BY_ZERO, OVERFLOW) in strict left-first postorder
  const exprNode = toExprNode(ast);
  const canonical = canonicalizeAst(exprNode);
  const normalizedExpr = formatAst(exprNode);

  return {
    ok: true,
    value: canonical.value,
    equals24: equalRational(canonical.value, TARGET_24),
    canonicalKey: canonical.canonicalKey,
    normalizedExpr,
  };
}
