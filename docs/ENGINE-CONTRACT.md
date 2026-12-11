# Better24 Mathematical Engine Contract (Phase 0)

**Status:** Draft for Sol 6.2 High Supervisor review  
**Implementations:** `packages/engine` (TypeScript, zero runtime npm dependencies) and `apple/Better24Engine` (Swift 6 Package, zero external dependencies).  
**Invariance Rule:** Both implementations MUST produce byte-identical canonical JSON output across all test vectors in `tests/check_parity.py` (`0` diffs).

---

## 1. Exact Rational Arithmetic (`Rational`)

Every value in Better24 is an exact reduced rational number $p/q$:
- **Representation:**
  - TypeScript: `{ num: bigint, den: bigint }` (converted to exact integers/strings in JSON).
  - Swift: `struct Rational: Hashable, Codable, Sendable { let num: Int64; let den: Int64 }` with overflow-checked arithmetic (`addingReportingOverflow`, `multipliedReportingOverflow`, etc.).
- **Canonical Invariants:**
  - `den > 0` always (division by zero returns an explicit error, never `NaN`/`Infinity`/crash).
  - If `num == 0`, then `den == 1`.
  - `gcd(|num|, den) == 1`.
- **Target Constant:** `TARGET = 24/1`.
- **Display Format:**
  - If `den == 1`, render as `"<num>"` (e.g., `"24"`, `"-3"`).
  - Otherwise, render as `"<num>/<den>"` (e.g., `"8/3"`, `"-1/3"`).
- **Safe Bounds:** Reject any operation whose intermediate numerator or denominator would overflow signed 64-bit integer range (in both TS and Swift, enforce `INT64_MIN < x <= INT64_MAX`, specifically rejecting `INT64_MIN` negation overflow and intermediate values outside `[-2^62, 2^62]`).

---

## 2. Operations & Expression AST

Four binary operations (`Op`):
- `add` (`+`), `sub` (`-`), `mul` (`*`), `div` (`/`)
- Strictly disallowed: exponents, roots, factorials, unary minus on inputs, concatenation (`2` and `4` -> `24`).
- Intermediate fractions (`den > 1`) and intermediate negative values (`num < 0`) ARE permitted.

### 2.1 Canonical Expression Normal Form (for Distinct Solution Counting & Cross-Language Parity)
To avoid counting trivial commutative/associative permutations (`(a + b) + c` vs `a + (b + c)`, `a * b` vs `b * a`) as separate solutions, every binary expression tree is converted into a deterministic **Canonical AST** before deduplication:
1. **Addition flattening (`sum`):** Flatten nested `+` and `-` into a multiset of positive terms and negative terms:
   - `a + b` merges positive/negative bags of `a` and `b`.
   - `a - b` merges positive bag of `a` with negative bag of `b`, and negative bag of `a` with positive bag of `b`.
   - Sort positive terms lexicographically by their canonical key; sort negative terms lexicographically by their canonical key.
   - Canonical key: `"(+ " + pos.join(" ") + " | - " + neg.join(" ") + ")"`.
   - **Guard:** A `sum` node must retain its exact provenance of input leaf multiset (4 leaves total) and is only constructed from legal binary derivations (every intermediate binary step in the derivation had non-zero divisor).
2. **Multiplication flattening (`prod`):** Flatten nested `*` and `/` into numerator factors and denominator factors:
   - `a * b` merges numerator/denominator bags of `a` and `b`.
   - `a / b` merges numerator bag of `a` with denominator bag of `b`, and denominator bag of `a` with numerator bag of `b`.
   - Sort numerator factors lexicographically; sort denominator factors lexicographically.
   - Canonical key: `"(* " + numFactors.join(" ") + " | / " + denFactors.join(" ") + ")"`.
3. **Leaf (`lit`):** Canonical key is decimal integer string (e.g., `"8"`).

Two derivations represent the **same distinct solution** iff their Canonical AST keys are identical.

### 2.2 Human-Readable Formatting & Preferred Solution Selection
For each canonical equivalence class, keep the **simplest valid binary derivation tree** ranked deterministically by:
1. Lowest structural complexity score (defined in §3.2).
2. Does not use non-integer intermediate fractions (prefer `false` over `true`).
3. Does not use negative intermediate values (prefer `false` over `true`).
4. Does not use division (prefer `false` over `true`).
5. Lexicographically smallest formatted human-readable infix string (using minimal parentheses and ASCII operators `+`, `-`, `*`, `/` in canonical strings; UI may render `*`/`/`/`-` as `×`/`÷`/`−`).

Format rules for a binary derivation tree (minimal parentheses, deterministic):
- Precedence: `+`/`-` = 1, `*`/`/` = 2, leaf = 3.
- Left child needs parens iff `child.prec < parent.prec`.
- Right child needs parens iff:
  - `child.prec < parent.prec`, OR
  - `parent.op == sub` and `child.prec == 1` (`a - (b + c)`, `a - (b - c)`), OR
  - `parent.op == div` and `child.prec <= 2` (`a / (b * c)`, `a / (b / c)`).
- Spaces around binary operators: `"<left> <op> <right>"`, e.g., `"8 / (3 - 8 / 3)"`.

---

## 3. Exhaustive Solver & 5-Factor Mathematical Difficulty Classification

### 3.1 Input Hand & Solver Guarantee
- Input: 4 positive integers `[a, b, c, d]` (each in `1..24`, supporting Classic `1..9`, Playing Cards `1..10`, `1..13`, and future Double Digits `1..24`).
- Canonical hand key: sorted ascending comma-separated string, e.g., `"3,3,8,8"`.
- The solver exhaustively explores **all** binary reduction sequences of 4 items → 3 → 2 → 1 across all 4 operations (`+`, `-`, `*`, `/` with non-zero divisor), pruning only exact duplicate unordered pairs for commutative `+`/`*`.
- Guarantees:
  - **Completeness:** If any valid 4-number expression equals `24/1`, the solver finds it.
  - **Soundness:** Every returned solution evaluates to `24/1` and uses the exact 4 input numbers once each.

### 3.2 Structural Complexity Score (Per Binary Derivation Tree)
For a single binary derivation tree (3 binary operations total), its `complexityScore` is the sum of its 3 step costs:
- `+`: base `1`
- `*`: base `1`
- `-`: base `2` (+ `4` penalty if result `< 0`)
- `/`: base `3` (+ `6` penalty if result has `den > 1`, i.e., non-integer intermediate fraction)
- Additional nesting penalty: `+2` if a non-commutative operator (`-` or `/`) has a non-leaf right child (`a - (b ...)` or `a / (b ...)`).

### 3.3 Five Mathematical Properties (Per Solvable Hand)
1. `distinctSolutionCount`: integer `>= 1` (number of unique Canonical AST keys reaching `24/1`).
2. `requiresFraction`: `bool` — `true` iff **every** valid derivation uses at least one intermediate value with `den > 1`.
3. `requiresNegative`: `bool` — `true` iff **every** valid derivation uses at least one intermediate value `< 0`.
4. `addMulOnlySolvable`: `bool` — `true` iff at least one valid derivation uses only `+` and `*`.
5. `minComplexityScore`: integer — minimum `complexityScore` across all valid derivations.

### 3.4 Deterministic Difficulty Tier (`difficultyDots`: `1 | 2 | 3`, or `null` if unsolvable)
Computed deterministically from the 5 properties:
- **3 Dots (Hard):**
  `requiresFraction == true` OR `requiresNegative == true` OR (`distinctSolutionCount == 1 && minComplexityScore >= 7`) OR `minComplexityScore >= 9`.
- **1 Dot (Easy):**
  Not 3-dot, AND (`addMulOnlySolvable == true` OR (`distinctSolutionCount >= 5 && minComplexityScore <= 5`)).
- **2 Dots (Medium):**
  All remaining solvable hands.

*(Phase 0 will log the exact count of `1-dot`, `2-dot`, `3-dot`, and `unsolvable` hands across all 495 Classic `1–9` combinations so we can verify the distribution is well-balanced and intuitive — e.g., `3,3,8,8`, `1,3,4,6`, `1,4,5,6`, `1,5,5,5` MUST all classify as `3` dots; `6,4,1,1` and `8,3,1,1` MUST classify as `1` dot.)*

---

## 4. Interactive Tile-Merging Reducer State Machine

Pure, immutable state transitions powering both mobile tap UX and keyboard/desktop play:
- **State (`ReductionState`):**
  - `initialNumbers: [Int]` (length 4)
  - `tiles: [Tile]` where `Tile = { id: Int, value: Rational, expr: String, isDerived: Bool }` (initial tiles have `id = 0..3`, `isDerived = false`, `expr = "<n>"`)
  - `nextTileId: Int` (starts at `4`, increments by `1` on each merge)
  - `history: [ReductionStep]` where `ReductionStep = { leftTileId, rightTileId, op, resultTile, previousTiles }`
  - `status`: `"in_progress" | "solved" | "dead_end"`
    - `"solved"` iff `tiles.count == 1 && tiles[0].value == 24/1`.
    - `"dead_end"` iff `tiles.count == 1 && tiles[0].value != 24/1`.
- **Operations:**
  - `applyStep(state, leftTileId, op, rightTileId) -> Result<ReductionState, EngineError>`:
    - Rejects if `leftTileId == rightTileId`, either ID is not in `state.tiles`, `state.tiles.count < 2`, or `op == div && right.value == 0`.
    - Produces new tile `{ id: state.nextTileId, value: result, expr: formatted, isDerived: true }` placed at the lower index of `(left, right)` while removing both consumed tiles (preserving deterministic tile order).
  - `undoStep(state) -> ReductionState`: Pops last step from `history`, restores `previousTiles` and decrements `nextTileId` cleanly (no-op if `history` is empty).
  - `reset(state) -> ReductionState`: Restores the initial 4 tiles with empty `history`.

---

## 5. Strict Expression Parser & Verifier

Used for keyboard entry AND server-side multiplayer move validation:
- Accepts ASCII `+`, `-`, `*`, `/`, `(`, `)`, spaces, digits, and Unicode equivalents `×`, `÷`, `−`.
- **Strict Rules:**
  - Rejects empty input, unbalanced parentheses, unknown characters, unary minus (e.g., `-3 + 27`), trailing tokens, and multi-digit concatenation that does not match an actual input card.
  - Verifies **exact multiset equality** between parsed literal integers and the hand's 4 input numbers (every card used once and only once).
  - Evaluates in exact `Rational` arithmetic; rejects division by zero (`DIV_BY_ZERO`).
  - Returns structured result: `{ ok: true, value: Rational, equals24: Bool, canonicalKey: String }` OR `{ ok: false, errorCode: "SYNTAX_ERROR" | "WRONG_NUMBERS" | "DIV_BY_ZERO" | "OVERFLOW" | "EMPTY_INPUT" }`.

---

## 6. Progressive Tournament-Style Hints (3 Tiers)

Given a solvable hand's `preferredSolution` (a binary derivation tree `(left, op, right)`):
- **Tier 1 (`lastStepOp`):** Reveals only the root operation (e.g., `"Final step uses division (÷)"` — mirroring the classic 3-second "announce the last step" rule).
- **Tier 2 (`firstStep`):** Reveals the first (deepest leftmost) binary step of the preferred derivation (e.g., `"Try combining 8 ÷ 3 = 8/3"`).
- **Tier 3 (`fullSolution`):** Reveals the complete formatted `preferredSolution` plus `distinctSolutionCount` (e.g., `"8 / (3 - 8 / 3) = 24 (1 distinct solution)"`).
- If the hand is unsolvable (possible in authentic 52-card deal mode), all tiers explicitly report `{ solvable: false, message: "No solution exists for this hand." }`.

---

## 7. Deterministic Deck Generator & Non-LLM Computer Opponents

### 7.1 Portable SplitMix64 PRNG
Exact 64-bit unsigned SplitMix64 (`state += 0x9E3779B97F4A7C15`, standard bit-mix constants) implemented identically in TS (`BigInt` masked to `0xFFFFFFFFFFFFFFFFn`) and Swift (`UInt64` with `&+`, `&*`).

### 7.2 Deck Modes
- `classic_1_9`: Exhaustive 495-hand universe (`1..9` unordered 4-tuples), filterable by `difficultyFilter: "all" | 1 | 2 | 3` (solvable hands only), deterministic Fisher-Yates shuffle via SplitMix64, plus card metadata (`orientations` + `redHighlight` flag for `6` and `9` so square cards distinguish 6 from 9 cleanly without copying commercial trade dress).
- `playing_cards_a10`: Standard 40-card deck (`A=1 .. 10`, 4 suits `spades | hearts | diamonds | clubs`), dealt 4 cards per hand (`guaranteedSolvable: true | false`).
- `playing_cards_ak`: Standard 52-card deck (`A=1 .. K=13`, 4 suits), dealt 4 cards per hand (`guaranteedSolvable: true | false`).

### 7.3 Non-LLM Computer Opponents (`easy | medium | hard | master`)
Pure deterministic simulation taking `(seed, handAnalysis, skillLevel)` -> `BotDecision`:
- `willSolve: Bool` (can miss/forfeit, especially `easy` on fraction-required 3-dot hands; `master` solves almost all hands including fraction traps).
- `claimTimeMs: Int` (deterministic response-time curve scaling with `skillLevel` and `difficultyDots`, e.g., `easy`: 9–22s, `medium`: 6–15s, `hard`: 3.5–9s, `master`: 1.8–5s).
- `solveDurationMs: Int` (time after claim to finish tapping the 3 reduction steps).
- `chosenSolution: String | null` (e.g., `easy`/`medium` prefer non-fraction/add-mul solutions when available).
- Zero LLM calls, zero network calls, 100% deterministic for identical `(seed, hand, skillLevel)`.

---

## 8. Anonymous Local Solve-Time Telemetry Schema

Privacy-preserving local-only aggregation (zero user IDs, zero PII):
- `SolveRecord`: `{ handKey: String, deckType: DeckType, mathDots: 1 | 2 | 3, solveMs: Int, hintsUsed: Int, solved: Bool }`.
- `summarizeTelemetry(records: [SolveRecord]) -> TelemetrySummary`:
  - Per-tier (`1/2/3` dots) and per-hand counts (`attempts`, `solvedCount`, `solveRate`, `medianSolveMs` using deterministic lower-middle or averaged even median specified cleanly: `sorted[n/2]` if odd, `Math.floor((sorted[n/2 - 1] + sorted[n/2]) / 2)` if even).
  - Empirical difficulty flag (`"matches" | "harder_than_math" | "easier_than_math" | "insufficient_data"` when `solvedCount >= 5` and median solve time diverges meaningfully from tier baseline).
