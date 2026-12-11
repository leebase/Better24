# Better24 Mathematical Engine & 3-Way Parity Architecture

Better24's foundation is a **deterministic, zero-dependency exact-rational mathematical engine** specified once in [`docs/ENGINE-CONTRACT.md`](docs/ENGINE-CONTRACT.md) and implemented independently in three languages:

| Implementation | Location | Arithmetic Type | Runtime Dependencies |
|---|---|---|---|
| **TypeScript** | [`packages/engine/src/`](packages/engine/src/) | `BigInt` (`num / den`) | Zero |
| **Swift 6** | [`apple/Better24Engine/Sources/`](apple/Better24Engine/Sources/) | `Int128` (`num / den`) | Zero |
| **C11** | [`linux/src/b24_engine.{h,c}`](linux/src/b24_engine.c) | Guarded `__int128` (`num / den`) | Zero (C11 stdlib only) |

All three implementations are held to **0 behavioral differences** by a permanent differential parity gate (`make test-parity`).

---

## 1. Why Exact-Rational Arithmetic Is Non-Negotiable

Many 24 puzzles require intermediate fractions that IEEE-754 floating-point arithmetic represents inaccurately — for example:

- **`[3, 3, 8, 8]`:** $8 \div (3 - 8 \div 3) = 8 \div \tfrac{1}{3} = 24$
- **`[1, 3, 4, 6]`:** $6 \div (1 - 3 \div 4) = 6 \div \tfrac{1}{4} = 24$
- **`[1, 5, 5, 5]`:** $(5 - 1 \div 5) \times 5 = \tfrac{24}{5} \times 5 = 24$
- **`[3, 3, 7, 7]`:** $(3 + 3 \div 7) \times 7 = \tfrac{24}{7} \times 7 = 24$

Using floating-point tolerances (`abs(x - 24) < 1e-6`) risks both false negatives (rejecting valid fraction chains) and false positives (accepting values like `23.9999999`).

Better24 represents every tile and intermediate value as a **reduced exact rational** $\frac{p}{q}$ with $q > 0$, $\gcd(|p|, q) = 1$, and $0$ normalized to $\frac{0}{1}$:
- Division by zero is rejected cleanly before evaluation.
- Equality to `24` is an exact integer test: `num == 24 && den == 1`.
- Display formatting renders exact integers (`7`), simplified fractions (`8/3`), and signed values (`-5`) deterministically across all three engines.

---

## 2. Exhaustive Audit of the Classic 1–9 Domain

In the classic single-digit deck (four unordered numbers chosen with replacement from $1\text{–}9$), there are exactly $\binom{9 + 4 - 1}{4} = \mathbf{495}$ unique hands.

Better24's exhaustive solver evaluates every ordered permutation, operator triple, and binary expression tree shape across all 495 hands — **`3,801,600` expression trees audited** with **`0` formatter failures** and **`0` cross-language differences**:

| Classification | Hand Count | Share of Classic Deck | Meaning |
|---|---:|---:|---|
| **1 Diamond (Easy)** | **186** | 37.6% | Straightforward arithmetic (direct factors, add/mul-only or low-complexity paths) |
| **2 Diamonds (Medium)** | **195** | 39.4% | Multi-step combinations requiring grouping or mixed operations |
| **3 Diamonds (Hard)** | **23** | 4.6% | Rare/subtle solutions (unavoidable intermediate fractions, negative intermediates, or high structural complexity) |
| **Unsolvable** | **91** | 18.4% | Mathematically proven to have zero solutions reaching 24 |
| **Total Classic Hands** | **495** | **100.0%** | **404 solvable hands · 1,297 distinct canonical solutions** |

Beyond Classic `1–9`, the exact same solver dynamically analyzes:
- **Playing Cards `A–10`** (Ace = 1 through 10)
- **Playing Cards `A–K`** (Ace = 1, Jack = 11, Queen = 12, King = 13 — includes unsolvable deals for *No Solution* claims)
- **Double Digits** (`1–20` / expanded ranges where enabled)

---

## 3. AST Canonicalization & Solution Deduplication

Counting distinct solutions naively overcounts trivial algebraic rewrites like `(a + b) + c` vs `c + (b + a)`.

Better24 canonicalizes every valid expression AST before deduplication:
1. **Associative flattening:** Chains of `+` and `×` are flattened into multi-argument sums and products.
2. **Commutative sorting:** Operands of commutative operators (`+`, `×`) are sorted deterministically by canonical key.
3. **Signed & division normalization:** Preserves mathematically distinct structures while collapsing equivalent operand permutations (e.g., `6 * 4` and `4 * 6` produce one canonical solution).
4. **Deterministic ranking:** Solutions are ordered by structural simplicity so Hint Tier 3 and bot solution preferences always select the cleanest human-readable expression first.

---

## 4. Five-Factor Mathematical Difficulty + Empirical Drift

Each solvable hand is analyzed across five mathematical signals:
1. **`distinctSolutionCount`** — How many unique canonical solutions exist.
2. **`requiresFraction`** — Whether *every* valid solution requires a non-integer intermediate rational.
3. **`requiresNegative`** — Whether *every* valid solution requires a negative intermediate value.
4. **`hasAddMulOnlySolution`** — Whether a solution exists using only `+` and `×`.
5. **`minComplexityScore`** — Complexity of the simplest canonical solution tree.

Because mathematical complexity does not always match human intuition (some 1-solution hands like `[1, 1, 8, 3]` feel instant while some multi-solution hands trick people), Better24 also includes a **purely local empirical drift summarizer**:
- Stores up to **500 anonymous solve records** locally (deck type, hand key, math dot tier, solved boolean, active solve milliseconds — zero PII, never uploaded).
- Computes per-tier median solve times and flags individual hands as `calibrated`, `easier_than_rated`, or `harder_than_rated` once sufficient local play history accumulates.

---

## 5. Three-Tier Tournament Hint Engine

Hints are derived directly from the hand's cleanest canonical solution without revealing the whole answer at once:
- **Tier 1:** Final operation family (e.g. *"Final step uses division (÷)"*).
- **Tier 2:** Last-step pair (mirrors official tournament play where players announce the final step first, e.g. *"Combine 8 and 1/3 with ÷"*).
- **Tier 3:** Full canonical expression (e.g. `8 / (3 - 8 / 3)`).

---

## 6. Deterministic Deals & Non-LLM Computer Bots

### SplitMix64 Seeded Decks
Every seeded game uses an identical **64-bit SplitMix64 PRNG** with Fisher-Yates shuffling across TypeScript, Swift 6, and C11. Passing the same numeric seed (e.g. `42` or a daily date seed `20261211`) produces the **exact same card order** on a smartphone browser, an iPad, a Mac, and a Lunduke OS PC.

### Algorithmic Non-LLM Opponents
Rather than burning inference tokens or requiring internet access, Better24's computer opponents derive their moves deterministically from the exact solver + SplitMix64:
- Four skill tiers (`Easy`, `Medium`, `Hard`, `Master`) configure response latency bounds, preference for simpler vs. fractional solutions, and controlled miss probabilities on 3-dot hands.
- Once a bot claims a card, it executes its solution step-by-step on the tile rack with visible reductions — pause-aware and generation-guarded against stale timers.

---

## 7. Permanent 3-Way Differential Parity Gate (`tests/parity.mjs`)

Running `make test-parity` executes all three engines (`packages/engine`, `apple/Better24Engine`, and `build/b24_parity_cli`) against a shared test corpus and compares their JSON outputs field-by-field:

- **208 baseline verification vectors:** rational arithmetic edge cases, expression verification & error codes, classic & playing-card solver analyses, canonical keys, difficulty dot ratings, 3-tier hints, tile reducer sequences, SplitMix64 deck shuffles, and telemetry drift summaries.
- **31 deterministic bot replay scenarios:** across skill levels, difficulty tiers, and unsolvable hands.
- **Result on `main`:** **`208 + 31 = 239` vectors, `0` differences across TypeScript, Swift 6, and C11.**
