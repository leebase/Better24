# Better24 Mathematical Engine Contract (Phase 0)

**Status:** Approved with Amendments by Sol 6.2 High (`01a26386-170a-7c41-aa49-a2416d1b5490`) — all 10 amendments (`A1–A10`) incorporated verbatim.  
**Implementations:** `packages/engine` (TypeScript, Node 24 + strict `tsc --noEmit`, zero runtime npm dependencies) and `apple/Better24Engine` (Swift 6 Package, iOS 17+ / macOS 14+, zero external dependencies).  
**Invariance Rule:** Both implementations MUST produce byte-identical canonical JSON output across all test vectors in `tests/check_parity.py` (`0` diffs).

---

## 1. Exact Rational Arithmetic (`Rational`) [A1]

Every numeric value is an exact reduced rational number $p/q$:
- **Bounds & Canonical Form:**
  - Let $M = 2^{63} - 1 = 9223372036854775807$ (`Int64.max`).
  - Stored reduced values MUST satisfy $|p| \le M$ and $1 \le q \le M$ (note: `-Int64.max - 1` / `Int64.min` is strictly excluded so negation never overflows).
  - Zero is always represented as `0/1`.
  - $\gcd(|p|, q) = 1$.
  - Validate these invariants on every constructor and decoder entry point; reject out-of-range inputs with `OVERFLOW` and $q = 0$ with `DIV_BY_ZERO`.
  - **Raw String Decode Check (`parseRationalStrings` / `Rational.parseStrings`):** Enforce strict syntax (`-?(?:0|[1-9][0-9]*)`) -> `DIV_BY_ZERO` (`den == 0`) -> raw magnitude bounds (`|num| <= M` and `|den| <= M` -> `OVERFLOW`) BEFORE GCD reduction (e.g., `2^129 / 2^67 -> OVERFLOW`, `2^129 / 0 -> DIV_BY_ZERO`, `(2*M) / 2 -> OVERFLOW`). Wide 128-bit intermediate arithmetic and post-reduction bounds checks remain in force for `add`/`sub`/`mul`/`div`.
- **Exact Intermediate Arithmetic:**
  - Check zero divisor (`rhs.num == 0`) BEFORE division -> `DIV_BY_ZERO`.
  - Compute exact cross-products and sums in exact signed 128-bit arithmetic:
    - TypeScript: native `bigint`.
    - Swift: custom signed 128-bit helper built from Swift `Int64`/`UInt64` `multipliedFullWidth` / `addingReportingOverflow` (do NOT depend on `Int128` availability so `.iOS(.v17)` and `.macOS(.v14)` remain fully supported).
  - Normalize denominator sign (`q > 0`), reduce by exact 128-bit GCD, and THEN check $|p| \le M$ and $1 \le q \le M$ (returning `OVERFLOW` if the reduced result exceeds bounds).
  - Example boundary vectors pinned by parity tests: `M/2 + M/2 = M/1` (valid), `M/1 + 1/1 -> OVERFLOW`, `1/1 / 0/1 -> DIV_BY_ZERO`, `(-M)/1 - 1/1 -> OVERFLOW`.
- **Target Constant:** `TARGET = 24/1`.
- **JSON & Display Encoding:**
  - JSON object: `{"num":"<decimal>","den":"<decimal>"}` (both as canonical base-10 strings, e.g. `{"num":"8","den":"3"}`, `{"num":"0","den":"1"}`).
  - Human display string: `"<num>"` when `den == 1`, otherwise `"<num>/<den>"` (e.g., `"24"`, `"-3"`, `"8/3"`, `"-1/3"`).

---

## 2. Operations, Signed Structural Normal Form & Formatting [A2, A3]

Four binary operations (`Op`): `"add"` (`+`), `"sub"` (`-`), `"mul"` (`*`), `"div"` (`/`).
Strictly disallowed: exponents, roots, factorials, unary minus in user/derivation inputs, and digit concatenation. Intermediate fractions (`den > 1`) and negative values (`num < 0`) are allowed.

**Bytewise Sort Order:** Every sort and string tie-break in this contract MUST use **unsigned ASCII byte order** (`<` on raw UTF-8/ASCII code units — e.g., `a < b ? -1 : (a > b ? 1 : 0)` in TypeScript, never `localeCompare`; raw UTF-8 byte comparison `Array(a.utf8) == Array(b.utf8)` and `a.utf8.lexicographicallyPrecedes(b.utf8)` in Swift without Unicode-normalization `==` shortcuts).

### 2.1 Signed Structural Normal Form (Canonical Key) [A2]
Validate the original binary derivation tree FIRST (every binary division node MUST have a non-zero rational right operand and no overflow; e.g., `4 / (2 / (3 - 3))` is strictly invalid and MUST NEVER be canonicalized).

Every valid derivation node evaluates to `(value: Rational, sign: -1 | 0 | 1, key: String)` where `key` is the **unsigned structural key** (internal unary sign is hoisted into `sign`, never emitted as a user-facing operator):
1. **Leaf (`n`):**
   - `sign = 1` (all input cards are positive integers `1..24`), `key = "L(<decimal>)"` (e.g., `"L(8)"`).
2. **Maximal Additive Subtree (`+` / `-`):**
   - Collect all boundary children by traversing recursively through raw `+` and `-` nodes while tracking incoming polarity (`+1` for left child and right child of `+`; `-1` for right child of `-`), stopping at any non-additive node (leaf or `*`/`/`).
   - Normalize each boundary child to `(childValue, childSign, childKey)`.
   - Place each boundary child into `posTerms` or `negTerms`:
     - If `childSign == 0` (zero-valued boundary term), place `childKey` into `posTerms` (always positive bag).
     - Otherwise compute `effectiveSign = incomingPolarity * childSign`: if `+1`, place `childKey` in `posTerms`; if `-1`, place `childKey` in `negTerms`.
   - Sort `posTerms` and `negTerms` independently in unsigned ASCII byte order.
   - Let `S(P, N) = "S([" + P.join(",") + "]|[" + N.join(",") + "])"`.
   - Orient bags according to the subtree's exact rational `value`:
     - If `value > 0`: `sign = +1`, `key = S(posTerms, negTerms)`.
     - If `value < 0`: `sign = -1`, `key = S(negTerms, posTerms)` (swapping the full `posTerms` and `negTerms` bags — including any zero-valued boundary terms in `posTerms` — so `key` represents the unsigned positive magnitude structure; e.g., `((3 - 3) * 4 + 2) - 8` yields `-:S([L(8)]|[L(2),P([L(4),S([L(3)]|[L(3)])]|[])])`, whereas `8 - ((3 - 3) * 4 + 2)` yields `+:S([L(8),P([L(4),S([L(3)]|[L(3)])]|[])]|[L(2)])`).
     - If `value == 0`: `sign = 0`. Note zero-valued boundary terms stay in the positive bag of BOTH orientations: let `posZero = [k for zero-valued boundary terms]`, `posNZ = [k for non-zero terms in posTerms]`, `negNZ = [k for non-zero terms in negTerms]`. Form `k1 = S(sort(posZero + posNZ), sort(negNZ))` and `k2 = S(sort(posZero + negNZ), sort(posNZ))`, and pick `key = min_ascii(k1, k2)`.
3. **Maximal Multiplicative Subtree (`*` / `/`):**
   - Collect all boundary children by traversing recursively through raw `*` and `/` nodes while tracking incoming polarity (`+1` for numerator / left child / right child of `*`; `-1` for denominator / right child of `/`), stopping at any non-multiplicative node (leaf or `+`/`-`).
   - Normalize each boundary child to `(childValue, childSign, childKey)`:
     - Place `childKey` into `numFactors` (if incoming polarity `+1`) or `denFactors` (if incoming polarity `-1`).
     - Count how many boundary children (in EITHER `numFactors` or `denFactors`) have `childSign == -1`; track if any numerator factor has `childSign == 0`.
   - Sort `numFactors` and `denFactors` independently in unsigned ASCII byte order.
   - `key = "P([" + numFactors.join(",") + "]|[" + denFactors.join(",") + "])"`.
   - `sign`: if any numerator factor has `childSign == 0`, `sign = 0`; else `sign = (negativeFactorCount % 2 == 0) ? +1 : -1`.
4. **Root Canonical Key:**
   - For a root expression with `(sign, key)`:
     - If `sign == 1`: `"+:" + key`
     - If `sign == -1`: `"-:" + key`
     - If `sign == 0`: `"0:" + key`
   - Retain all factors and terms, including `1` and zero-producing subtrees. Exclude algebraic cancellation, distribution, and identity elimination. Every canonical key preserves the exact leaf multiset of each subtree.
   - **Pinned Parity Assertions:**
     - `(7 - 3) * (8 - 2)` and `(3 - 7) * (2 - 8)` MUST produce the exact same canonical key (`+:P([S([L(7)]|[L(3)]),S([L(8)]|[L(2)])]|[])`).
     - `(7 - 3) * (2 - 8)` produces a distinct key (`-:` sign, value `-24 != 24`).
     - `4 / (2 / (3 - 3))` is rejected as `DIV_BY_ZERO` (never canonicalized).

### 2.2 Tree-Preserving Minimal-Parentheses Formatting [A3]
Format a binary derivation tree so that re-parsing with the strict left-associative grammar (§5) reconstructs the **exact same binary AST** (preserving every intermediate fraction/negative step):
- Precedence: `add`/`sub` = `1`, `mul`/`div` = `2`, leaf = `3`.
- Left child needs parentheses iff `left.prec < parent.prec`.
- Right child needs parentheses iff `right.prec <= parent.prec` AND `right` is a binary node (parenthesizing lower-precedence children AND every equal-precedence right binary child — so `8 * (3 / 2) * 2` prints with explicit `(3 / 2)` and never mutates into `8 * 3 / 2 * 2`!).
- Operator tokens in canonical formatted strings: `" + "`, `" - "`, `" * "`, `" / "`.

---

## 3. Exhaustive Solver & 5-Factor Mathematical Difficulty Classification [A3]

### 3.1 Input Hand Validation & Exhaustive Enumeration
- Valid hand: exactly 4 integers `[a, b, c, d]`, each in `1..24`. Otherwise return `INVALID_HAND`.
- Canonical hand key: sorted ascending comma-separated decimal integers, e.g., `"3,3,8,8"`.
- Enumerate **all** legal binary derivation trees over the 4-element multiset, including **both operand orientations** `(L op R)` and `(R op L)` for all 4 operators (`+`, `-`, `*`, `/`) so representative ranking evaluates every valid infix ordering.
- Evaluate EVERY legal derivation reaching `24/1` BEFORE grouping by canonical key.

### 3.2 Per-Derivation Metrics & Structural Complexity Score
For each binary derivation node `(left, op, right)` producing rational `v`:
- `hasFraction = left.hasFraction || right.hasFraction || (v.den > 1)`
- `hasNegative = left.hasNegative || right.hasNegative || (v.num < 0)`
- `usesDiv = left.usesDiv || right.usesDiv || (op == div)`
- `addMulOnly = left.addMulOnly && right.addMulOnly && (op == add || op == mul)`
- `stepCost`:
  - `add`: `1`
  - `mul`: `1`
  - `sub`: `2 + (v.num < 0 ? 4 : 0)`
  - `div`: `3 + (v.den > 1 ? 6 : 0)`
- `nestingPenalty`: `+2` once per `sub` or `div` node whose `right` child is a binary (non-leaf) node.
- `complexityScore = left.complexityScore + right.complexityScore + stepCost + nestingPenalty`.

### 3.3 Representative Ranking & Global Preferred Solution
Rank any two valid derivations `A` and `B` using the strict lexicographic tuple (smaller wins):
1. `complexityScore` (ascending integer)
2. `hasFraction` (`false < true`)
3. `hasNegative` (`false < true`)
4. `usesDiv` (`false < true`)
5. `formattedExpr` (unsigned ASCII byte order)

- Group all derivations reaching `24/1` by their root canonical key (§2.1).
- For each canonical key, pick the single winning representative by the ranking tuple above.
- Sort the list `solutions` of canonical representatives in unsigned ASCII byte order of `canonicalKey` (so `solutions` array order is 100% deterministic!).
- Select `preferredSolution` as the single minimum across all canonical representatives by the ranking tuple above (which also equals the global minimum across all legal derivations).

### 3.4 Five Mathematical Properties & Difficulty Dots
For a **solvable** hand (`solutions.length >= 1`):
- `solvable: true`
- `distinctSolutionCount`: `solutions.length`
- `requiresFraction`: `true` iff **every** legal derivation reaching `24/1` has `hasFraction == true`.
- `requiresNegative`: `true` iff **every** legal derivation reaching `24/1` has `hasNegative == true`.
- `addMulOnlySolvable`: `true` iff **at least one** legal derivation reaching `24/1` has `addMulOnly == true`.
- `minComplexityScore`: minimum `complexityScore` across all legal derivations reaching `24/1`.
- `difficultyDots` (evaluated strictly in **Hard -> Easy -> Medium** order):
  1. `3` (Hard) if `requiresFraction == true` OR `requiresNegative == true` OR (`distinctSolutionCount == 1 && minComplexityScore >= 7`) OR `minComplexityScore >= 9`.
  2. `1` (Easy) else if `addMulOnlySolvable == true` OR (`distinctSolutionCount >= 5 && minComplexityScore <= 5`).
  3. `2` (Medium) otherwise.
- `preferredSolution`: `{ canonicalKey, expr, complexityScore, hasFraction, hasNegative, usesDiv, addMulOnly }`.

For an **unsolvable** hand:
- `solvable: false`
- `distinctSolutionCount: 0`
- `requiresFraction: null`
- `requiresNegative: null`
- `addMulOnlySolvable: false`
- `minComplexityScore: null`
- `difficultyDots: null`
- `preferredSolution: null`
- `solutions: []`

---

## 4. Interactive Tile-Merging Reducer State Machine [A4]

- **Initial State (`createReducerState(hand)`):**
  - Validates `hand` (4 integers in `1..24`, else `INVALID_HAND`).
  - Creates 4 tiles in deal order with `id = 0, 1, 2, 3`, `value = hand[i]/1`, `expr = "<hand[i]>"`, `prec = 3`, `isDerived = false`.
  - `nextTileId = 4`, `history = []`, `revision = 0`, `status = "in_progress"`.
- **Error Precedence (`applyStep(state, leftTileId, op, rightTileId)`):**
  1. `INVALID_OP` if `op` is not one of `"add" | "sub" | "mul" | "div"`.
  2. `TERMINAL_STATE` if `state.tiles.length < 2` (i.e., already `"solved"` or `"dead_end"`).
  3. `SAME_TILE` if `leftTileId == rightTileId`.
  4. `UNKNOWN_TILE` if either `leftTileId` or `rightTileId` is not currently present in `state.tiles`.
  5. Arithmetic errors from `Rational` evaluation (`DIV_BY_ZERO`, `OVERFLOW`).
  - Failed moves MUST NOT mutate or alter state.
- **Success Transition:**
  - Evaluates `left.value <op> right.value` in submitted order.
  - Formats `resultExpr` using §2.2 AST-preserving minimal parentheses (`prec = 1` for `add`/`sub`, `2` for `mul`/`div`).
  - Creates `resultTile = { id: state.nextTileId, value, expr: resultExpr, prec, isDerived: true }`.
  - Inserts `resultTile` at `min(leftIndex, rightIndex)` while removing both consumed tiles (preserving relative order of untouched tiles).
  - Appends `{ leftTileId, rightTileId, op, resultTile, previousTiles }` to `history`, increments `nextTileId += 1`, `revision += 1`.
  - Derives `status`: `"solved"` if `tiles.length == 1 && tiles[0].value == 24/1`; `"dead_end"` if `tiles.length == 1 && tiles[0].value != 24/1`; else `"in_progress"`.
- **Undo (`undoStep(state)`):**
  - If `history` is empty, returns state unchanged.
  - Pops last step, restores `previousTiles`, decrements `nextTileId -= 1`, increments `revision += 1` (monotonic revision counter for Phase 1 server replay safety even when undo reuses tile IDs), and recomputes `status` (`"in_progress"`).
- **Reset (`reset(state)`):**
  - Restores initial 4 tiles (`id = 0..3`), `history = []`, `nextTileId = 4`, `revision += 1`, `status = "in_progress"`.

---

## 5. Strict Expression Parser & Verifier [A5]

`verifyExpression(hand, input)` validates a candidate expression string against an authoritative 4-card `hand`:
- **Input Size & Character Allowlist:**
  - Maximum input size: `128` UTF-8 bytes.
  - Allowed characters ONLY: ASCII digits `'0'..'9'`, ASCII space `' '` (`U+0020`), `'('`, `')'`, `'+'`, `'-'`, `'*'`, `'/'`, and Unicode operator aliases `'×'` (`U+00D7` -> `*`), `'÷'` (`U+00F7` -> `/`), `'−'` (`U+2212` -> `-`). Tabs/newlines/other whitespace or characters -> `SYNTAX_ERROR`.
- **Tokenization & Grammar:**
  - Tokenize BEFORE dropping spaces so `"1 2"` stays two separate integer tokens (never concatenated into `12`).
  - Reject leading zeros on integer tokens (e.g., `"08"`, `"00"` -> `SYNTAX_ERROR`).
  - Left-associative binary grammar (no unary minus/plus):
    - `Expr := Term (('+' | '-') Term)*`
    - `Term := Factor (('*' | '/') Factor)*`
    - `Factor := INT | '(' Expr ')'`
- **Strict Error Precedence:**
  1. `INVALID_HAND` (hand is not 4 integers in `1..24`).
  2. `INPUT_TOO_LONG` (`utf8ByteLength(input) > 128`).
  3. `EMPTY_INPUT` (empty string or contains only ASCII spaces `U+0020`).
  4. `SYNTAX_ERROR` (disallowed character, leading zero, malformed grammar, unbalanced parens, unary minus, trailing tokens).
  5. `WRONG_NUMBERS` (complete valid parse tree whose sorted decimal integer token strings do NOT equal the sorted decimal strings of `hand` — checked BEFORE integer conversion so giant digit tokens like `"99999999999999999999999"` fail cleanly as `WRONG_NUMBERS` rather than overflow!).
  6. Arithmetic errors (`DIV_BY_ZERO`, `OVERFLOW`) evaluated strictly in **left-first postorder** traversal of the AST.
- **Success Payload:**
  `{ ok: true, value: Rational, equals24: Bool, canonicalKey: String, normalizedExpr: String }` (where `canonicalKey` uses §2.1 and `normalizedExpr` uses §2.2). Server callers in Phase 1 decide whether `equals24 == false` is rejected or forfeits a claim.

---

## 6. Progressive Tournament-Style Hints (3 Tiers) [A6]

`getHint(handAnalysis, tier)` where `tier` is `1 | 2 | 3`:
- **Unsolvable Payload (identical across all 3 tiers):**
  `{ solvable: false, tier, kind: "unsolvable", message: "No solution exists for this hand." }`
- **Display Glyphs in Hint Messages:** `add` -> `"+"` (`"addition (+)"`), `sub` -> `"−"` (`"subtraction (−)"`), `mul` -> `"×"` (`"multiplication (×)"`), `div` -> `"÷"` (`"division (÷)"`).
- **Solvable Payloads (derived strictly from `handAnalysis.preferredSolution` binary tree):**
  - **Tier 1 (`lastStepOp`):** Root binary node's operator `op`:
    `{ solvable: true, tier: 1, kind: "last_step_op", op, message: "Final step uses <opLabel>" }`
    (e.g., `"Final step uses division (÷)"`).
  - **Tier 2 (`firstStep`):** First binary node visited in **left-first postorder** traversal of the preferred tree (whose operands are both leaves, yielding exact rational `result`):
    `{ solvable: true, tier: 2, kind: "first_step", left: Rational, op, right: Rational, result: Rational, message: "Try combining <leftDisp> <opGlyph> <rightDisp> = <resultDisp>" }`
    (e.g., `"Try combining 8 ÷ 3 = 8/3"`).
  - **Tier 3 (`fullSolution`):** Complete tree-preserving formatted expression and distinct count:
    `{ solvable: true, tier: 3, kind: "full_solution", expr, distinctSolutionCount, message: "<expr> = 24 (<N> distinct <solution|solutions>)" }`
    (singular `"solution"` when `N == 1`, plural `"solutions"` when `N != 1`).

---

## 7. SplitMix64 PRNG, Decks & Non-LLM Bots [A7, A8]

### 7.1 SplitMix64 PRNG [A7]
Exact unsigned 64-bit algorithm (all additions, multiplications, and shifts wrap modulo $2^{64}$):
```
state = (state + 0x9E3779B97F4A7C15) mod 2^64
z = state
z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) mod 2^64
z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) mod 2^64
z = z ^ (z >> 31)
return z
```
- Seeds and raw 64-bit draws are encoded in JSON as **unsigned base-10 decimal strings** (e.g., `"0"`, `"18446744073709551615"`). Every string seed entry point MUST enforce the exact unsigned ASCII decimal grammar `^(?:0|[1-9][0-9]*)$` within `0 .. 2^64 - 1` (rejecting `"+5"`, `"-0"`, `"0x10"`, `" 42 "`).
- **Unbiased bounded integer `nextBelow(n)`** (`1 <= n <= 2^64 - 1`, i.e., `UInt64.max`):
  - Compute `threshold = (2^64 - n) mod n` (equivalently `2^64 mod n`).
  - Loop: draw `r = nextU64()`; while `r < threshold`, draw again; return `r mod n`.
- **Descending Fisher-Yates Shuffle** of array `items[0..len-1]`:
  - For `i = len - 1` down to `1`: `j = nextBelow(i + 1)`; swap `items[i]` and `items[j]`.

### 7.2 Deck Generation [A7]
- **`classic_1_9`:**
  - Generate all 495 unordered 4-tuples `(a, b, c, d)` with `1 <= a <= b <= c <= d <= 9` in lexicographic numeric tuple order (`a` outer loop `1..9`, `b` `a..9`, `c` `b..9`, `d` `c..9`).
  - Filter BEFORE shuffling: keep only solvable hands matching `difficultyFilter` (`"all"` keeps all 404 solvable; `1`, `2`, or `3` keeps only that dot tier). If filter matches 0 hands, return empty deck `{ hands: [], exhausted: true }`.
  - Shuffle the filtered list once using descending Fisher-Yates with `seed`.
  - Each dealt Classic card attaches deterministic per-slot presentation metadata:
    - `slots[0..3]`: `{ value: Int, redHighlight: (value == 6 || value == 9), rotationDeg: [0, 90, 180, 270][slotIndex] }` (fixed geometric quadrant orientation, consuming zero extra RNG draws).
- **`playing_cards_a10` (40 cards, ranks `1..10`) & `playing_cards_ak` (52 cards, ranks `1..13`):**
  - Canonical initial deck order: **rank outer (`1..maxRank`), suit inner (`"spades"`, `"hearts"`, `"diamonds"`, `"clubs"`)**.
  - Stable card ID: `"<rank>_<suit>"` (e.g., `"1_spades"`, `"13_clubs"`).
  - Shuffle the full 40- or 52-card deck ONCE using descending Fisher-Yates with `seed`.
  - Deal consecutive non-overlapping blocks of 4 cards (`[0..3]`, `[4..7]`, ... -> 10 blocks for `a10`, 13 blocks for `ak`).
  - If `guaranteedSolvable == true`: inspect each consecutive block in order, **skip unsolvable blocks without consuming any additional RNG draws**, emit solvable blocks until all blocks are consumed, and set `exhausted = true` once no remaining blocks exist.
  - If `guaranteedSolvable == false`: emit every consecutive block (including unsolvable ones, where `claimNoSolution` is valid iff `solvable == false`).

### 7.3 Non-LLM Computer Opponents (`simulateBotDecision`) [A8]
Pure deterministic function `(seed, hand, skillLevel) -> BotDecision` using exact SplitMix64 (`nextBelow`):
- **Rule 0 (Unsolvable Hand):** If `handAnalysis.solvable == false`, consume **0** RNG draws and return `{ willSolve: false, claimTimeMs: 0, solveDurationMs: 0, chosenSolution: null, executionSteps: [] }`.
- **Decision Table (Keyed by `skillLevel` × `difficultyDots`, with `requiresFraction` modifier):**

  | Skill | Dots | `solveChancePct` (`0..100`) | Fraction-Required `solveChancePct` | `claimTimeMs` `[min, max]` (inclusive) | `solveDurationMs` `[min, max]` (inclusive) |
  |---|---:|---:|---:|---|---|
  | `easy` | 1 | `85` | `85` | `[7000, 13000]` | `[2500, 4500]` |
  | `easy` | 2 | `60` | `60` | `[10000, 18000]` | `[3500, 6000]` |
  | `easy` | 3 | `30` | `15` | `[14000, 24000]` | `[4500, 7500]` |
  | `medium` | 1 | `95` | `95` | `[4500, 8500]` | `[1800, 3200]` |
  | `medium` | 2 | `80` | `80` | `[6500, 12500]` | `[2400, 4200]` |
  | `medium` | 3 | `55` | `35` | `[9500, 16500]` | `[3200, 5500]` |
  | `hard` | 1 | `99` | `99` | `[2800, 5200]` | `[1200, 2200]` |
  | `hard` | 2 | `92` | `92` | `[4000, 7500]` | `[1600, 2800]` |
  | `hard` | 3 | `80` | `70` | `[5500, 10500]` | `[2200, 3800]` |
  | `master` | 1 | `100` | `100` | `[1600, 3000]` | `[800, 1400]` |
  | `master` | 2 | `98` | `98` | `[2200, 4200]` | `[1000, 1800]` |
  | `master` | 3 | `95` | `92` | `[3000, 5800]` | `[1400, 2400]` |

- **Exact RNG Draw Order (on solvable hand):**
  1. `roll = nextBelow(100)`. `effectivePct = requiresFraction ? fracPct : basePct`. `willSolve = (roll < effectivePct)`.
  2. If `!willSolve`: stop (no further RNG draws) and return `{ willSolve: false, claimTimeMs: 0, solveDurationMs: 0, chosenSolution: null, executionSteps: [] }`.
  3. `claimTimeMs = claimMin + nextBelow(claimMax - claimMin + 1)`.
  4. `solveDurationMs = solveMin + nextBelow(solveMax - solveMin + 1)`.
- **Solution Selection:**
  - `easy` and `medium`: select the first non-empty pool among: (1) derivations with `addMulOnly == true`, (2) derivations with `hasFraction == false`, (3) all legal derivations; pick the minimum derivation in that pool by the §3.3 global ranking tuple.
  - `hard` and `master`: use `handAnalysis.preferredSolution`.
- **Replayable Execution Steps (`executionSteps`):**
  - Assign leaves of the chosen binary tree left-to-right to the **lowest matching unused initial tile ID (`0..3`)** in `hand`, then emit the 3 reducer steps `{ leftTileId, op, rightTileId }` in left-first postorder matching §4 `nextTileId` assignment (`4`, `5`, `6`).

---

## 8. Anonymous Local Solve-Time Telemetry Schema [A9]

Zero user IDs, zero PII, integer-only deterministic aggregation:
- **Valid `SolveRecord`:**
  - `handKey`: valid canonical 4-card hand key (sorted ascending comma-separated ints in `1..24`).
  - `deckType`: `"classic_1_9" | "playing_cards_a10" | "playing_cards_ak"`.
  - `mathDots`: `1 | 2 | 3` (integer).
  - `solveMs`: positive integer in `1 .. 9007199254740991` (`2^53 - 1`, `Number.MAX_SAFE_INTEGER`) — invalid if `<= 0`, `> 9007199254740991`, or non-integer.
  - `hintsUsed`: integer `0..3` (count of distinct hint tiers revealed).
  - `solved`: boolean.
  - Invalid records are rejected explicitly with `INVALID_TELEMETRY_RECORD`.
- **Aggregation (`summarizeTelemetry(records)`):**
  - Groups into:
    - `tiers`: grouped by `(deckType, mathDots)`, sorted ascending by unsigned ASCII `deckType` then numeric `mathDots`.
    - `hands`: grouped by `(deckType, mathDots, handKey)`, sorted ascending by `deckType`, `mathDots`, then unsigned ASCII `handKey`.
  - Per group metrics:
    - `attempts`: total records in group.
    - `solvedCount`: count of records with `solved == true`.
    - `solveRate`: exact pair `{ solved: solvedCount, attempts }` (no floating-point rounding drift!).
    - `medianSolveMs`: computed from **`solved == true` records only** sorted ascending; `null` if `solvedCount == 0`; `sorted[n/2]` if odd; `floor((sorted[n/2 - 1] + sorted[n/2]) / 2)` if even.
  - **Empirical Drift Classification (per hand group):**
    - Baseline = `tiers[(deckType, mathDots)].medianSolveMs` (pooled median for the same deck and tier).
    - If `solvedCount < 5` OR `baseline == null` OR `medianSolveMs == null`: `"insufficient_data"`.
    - Else using exact integer cross-multiplication (inclusive thresholds):
      - If `5 * medianSolveMs <= 4 * baseline` (`<= 4/5`): `"easier_than_math"`.
      - Else if `4 * medianSolveMs >= 5 * baseline` (`>= 5/4`): `"harder_than_math"`.
      - Else: `"matches"`.

---

## 9. Canonical JSON Wire Format for Parity Testing [A10]

Both `packages/engine/bin/parity-cli.mjs` and `apple/Better24Engine` (`Better24ParityCLI`) MUST serialize canonical JSON with:
- Exact deterministic key ordering matching the contract schemas (minified, no trailing whitespace, single trailing `\n` LF).
- Exact UTF-8 escaping (standard RFC 8259 JSON escaping; no unnecessary `/` escaping; UTF-8 glyphs `×`, `÷`, `−` emitted unescaped as UTF-8).
- Exact numeric/string encodings: `Rational` components and `uint64` seeds/draws as decimal strings; counts/scores/milliseconds/dots as JSON integers; absent values as `null`.
