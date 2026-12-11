export type EngineErrorCode =
  | "DIV_BY_ZERO"
  | "OVERFLOW"
  | "INVALID_HAND"
  | "INVALID_OP"
  | "TERMINAL_STATE"
  | "SAME_TILE"
  | "UNKNOWN_TILE"
  | "INPUT_TOO_LONG"
  | "EMPTY_INPUT"
  | "SYNTAX_ERROR"
  | "WRONG_NUMBERS"
  | "INVALID_TELEMETRY_RECORD"
  | "INVALID_ARGUMENT";

export class EngineError extends Error {
  readonly code: EngineErrorCode;

  constructor(code: EngineErrorCode, message?: string) {
    super(message ?? code);
    this.name = "EngineError";
    this.code = code;
  }
}

export type Op = "add" | "sub" | "mul" | "div";

export const ALL_OPS: readonly Op[] = ["add", "sub", "mul", "div"];

export function isValidOp(value: unknown): value is Op {
  return value === "add" || value === "sub" || value === "mul" || value === "div";
}

const utf8Encoder = new TextEncoder();

/**
 * Compares two strings in unsigned UTF-8 / ASCII byte order.
 */
export function compareAscii(a: string, b: string): number {
  if (a === b) return 0;
  const lenA = a.length;
  const lenB = b.length;
  const minLen = lenA < lenB ? lenA : lenB;
  let allAscii = true;
  for (let i = 0; i < minLen; i++) {
    const ca = a.charCodeAt(i);
    const cb = b.charCodeAt(i);
    if (ca >= 0x80 || cb >= 0x80) {
      allAscii = false;
      break;
    }
    if (ca !== cb) return ca < cb ? -1 : 1;
  }
  if (allAscii) {
    for (let i = minLen; i < lenA; i++) {
      if (a.charCodeAt(i) >= 0x80) {
        allAscii = false;
        break;
      }
    }
    for (let i = minLen; i < lenB; i++) {
      if (b.charCodeAt(i) >= 0x80) {
        allAscii = false;
        break;
      }
    }
  }
  if (allAscii) {
    return lenA < lenB ? -1 : 1;
  }
  const bytesA = utf8Encoder.encode(a);
  const bytesB = utf8Encoder.encode(b);
  const minBytes = bytesA.length < bytesB.length ? bytesA.length : bytesB.length;
  for (let i = 0; i < minBytes; i++) {
    const ba = bytesA[i]!;
    const bb = bytesB[i]!;
    if (ba !== bb) return ba < bb ? -1 : 1;
  }
  return bytesA.length < bytesB.length ? -1 : (bytesA.length > bytesB.length ? 1 : 0);
}

export const RATIONAL_MAX = 9223372036854775807n;

export interface Rational {
  readonly num: bigint;
  readonly den: bigint;
}

export const TARGET_24: Rational = { num: 24n, den: 1n };

function gcdBigInt(a: bigint, b: bigint): bigint {
  let x = a < 0n ? -a : a;
  let y = b < 0n ? -b : b;
  while (y !== 0n) {
    const t = x % y;
    x = y;
    y = t;
  }
  return x;
}

/**
 * Constructs a canonical reduced Rational with |num| <= Int64.max and 1 <= den <= Int64.max.
 */
export function makeRational(num: bigint, den: bigint = 1n): Rational {
  if (den === 0n) {
    throw new EngineError("DIV_BY_ZERO");
  }
  if (num === 0n) {
    return { num: 0n, den: 1n };
  }
  let n = num;
  let d = den;
  if (d < 0n) {
    n = -n;
    d = -d;
  }
  const absN = n < 0n ? -n : n;
  const g = gcdBigInt(absN, d);
  n /= g;
  d /= g;
  const reducedAbsN = n < 0n ? -n : n;
  if (reducedAbsN > RATIONAL_MAX || d < 1n || d > RATIONAL_MAX) {
    throw new EngineError("OVERFLOW");
  }
  return { num: n, den: d };
}

const CANONICAL_INT_RE = /^-?(?:0|[1-9][0-9]*)$/;

export function parseRationalStrings(numStr: string, denStr: string): Rational {
  if (!CANONICAL_INT_RE.test(numStr) || !CANONICAL_INT_RE.test(denStr)) {
    throw new EngineError("INVALID_ARGUMENT", "Invalid rational decimal string");
  }
  const num = BigInt(numStr);
  const den = BigInt(denStr);
  if (den === 0n) {
    throw new EngineError("DIV_BY_ZERO");
  }
  const absNum = num < 0n ? -num : num;
  const absDen = den < 0n ? -den : den;
  if (absNum > RATIONAL_MAX || absDen > RATIONAL_MAX) {
    throw new EngineError("OVERFLOW");
  }
  return makeRational(num, den);
}

export function addRational(a: Rational, b: Rational): Rational {
  return makeRational(a.num * b.den + b.num * a.den, a.den * b.den);
}

export function subRational(a: Rational, b: Rational): Rational {
  return makeRational(a.num * b.den - b.num * a.den, a.den * b.den);
}

export function mulRational(a: Rational, b: Rational): Rational {
  return makeRational(a.num * b.num, a.den * b.den);
}

export function divRational(a: Rational, b: Rational): Rational {
  if (b.num === 0n) {
    throw new EngineError("DIV_BY_ZERO");
  }
  return makeRational(a.num * b.den, a.den * b.num);
}

export function evalRationalOp(a: Rational, op: Op, b: Rational): Rational {
  switch (op) {
    case "add":
      return addRational(a, b);
    case "sub":
      return subRational(a, b);
    case "mul":
      return mulRational(a, b);
    case "div":
      return divRational(a, b);
  }
}

export function equalRational(a: Rational, b: Rational): boolean {
  return a.num === b.num && a.den === b.den;
}

export function formatRationalDisplay(r: Rational): string {
  return r.den === 1n ? r.num.toString() : `${r.num.toString()}/${r.den.toString()}`;
}
