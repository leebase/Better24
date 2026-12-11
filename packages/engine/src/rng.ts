import { EngineError } from "./rational.ts";

const U64_MASK = 0xffffffffffffffffn;
const U64_MOD = 1n << 64n;
const U64_MAX = U64_MOD - 1n;

export class SplitMix64 {
  private state: bigint;

  constructor(seed: bigint | number | string) {
    let s: bigint;
    if (typeof seed === "bigint") {
      s = seed;
    } else if (typeof seed === "string") {
      s = parseU64Seed(seed);
    } else if (typeof seed === "number") {
      if (!Number.isSafeInteger(seed) || seed < 0) {
        throw new EngineError("INVALID_ARGUMENT", "Seed must be uint64");
      }
      s = BigInt(seed);
    } else {
      throw new EngineError("INVALID_ARGUMENT", "Seed must be uint64");
    }
    if (s < 0n || s >= U64_MOD) {
      throw new EngineError("INVALID_ARGUMENT", "Seed must be uint64");
    }
    this.state = s;
  }

  nextU64(): bigint {
    this.state = (this.state + 0x9e3779b97f4a7c15n) & U64_MASK;
    let z = this.state;
    z = ((z ^ (z >> 30n)) * 0xbf58476d1ce4e5b9n) & U64_MASK;
    z = ((z ^ (z >> 27n)) * 0x94d049bb133111ebn) & U64_MASK;
    z = z ^ (z >> 31n);
    return z;
  }

  /**
   * Unbiased uniform integer in [0, n - 1] for 1 <= n <= 2^64 - 1.
   */
  nextBelow(n: bigint): bigint {
    if (n < 1n || n > U64_MAX) {
      throw new EngineError("INVALID_ARGUMENT", "nextBelow bound out of range");
    }
    const threshold = (U64_MOD - n) % n;
    while (true) {
      const r = this.nextU64();
      if (r >= threshold) {
        return r % n;
      }
    }
  }

  /**
   * Descending Fisher-Yates shuffle in-place.
   */
  shuffleInPlace<T>(items: T[]): T[] {
    for (let i = items.length - 1; i >= 1; i--) {
      const j = Number(this.nextBelow(BigInt(i + 1)));
      const tmp = items[i]!;
      items[i] = items[j]!;
      items[j] = tmp;
    }
    return items;
  }
}

export function parseU64Seed(seedStr: string): bigint {
  if (typeof seedStr !== "string" || !/^(?:0|[1-9][0-9]*)$/.test(seedStr)) {
    throw new EngineError("INVALID_ARGUMENT", "Seed must be canonical unsigned decimal string");
  }
  const s = BigInt(seedStr);
  if (s < 0n || s >= U64_MOD) {
    throw new EngineError("INVALID_ARGUMENT", "Seed exceeds uint64");
  }
  return s;
}
