# Better24 — Phase 0 Implementation Plan: Canonical Math Engine & Cross-Language Parity Gate

**Author / Planner:** Chief of Staff (Gemini 4 Neon High)  
**Supervisor:** Sol 6.2 High (`APPROVED_WITH_AMENDMENTS`, session `01a26386-170a-7c41-aa49-a2416d1b5490` — all 10 amendments `A1–A10` incorporated)  
**Implementation:** Gemini 4 Hydrogen High  
**Independent Reviewer:** Opus 5.5 High  
**Repository:** Better24 (`main`)  
**License:** Apache License, Version 2.0 (`LICENSE`)

---

## 1. Objective & Scope

Build and independently verify the **canonical Better24 mathematical engine** in **both TypeScript (`packages/engine`) and Swift 6 (`apple/Better24Engine`)** implementing 100% of `docs/ENGINE-CONTRACT.md` (`A1–A10`), proving **`0` behavioral diffs** across all **495** Classic `1–9` 4-number combinations, **100** seeded Playing-Card deals (`A–10` and `A–K`), tile-merging reductions, strict expression parsing/verification, 3-tier tournament hints, deterministic non-LLM bots, SplitMix64 draws, and anonymous solve-time telemetry aggregation.

**Explicitly Out of Scope for Phase 0:**
- Web UI, WebSocket server, and Docker container (Phase 1).
- SwiftUI iOS / iPadOS / Apple Silicon Mac UI and Xcode app project (Phase 2).
- Any live deployment to `192.168.8.10`.

---

## 2. Deliverables

1. **Zero-Runtime-Dependency TypeScript Engine (`packages/engine/`):**
   - Pin Node `>=24.0.0` (`package.json` `"type": "module"`, zero runtime `dependencies`, lockfile-audited `typescript` `devDependency` only — record `typescript` Apache-2.0 license in `docs/PHASE0-REPORT.md`).
   - Strict `tsconfig.json` (`"module": "NodeNext"`, `"moduleResolution": "NodeNext"`, `"strict": true`, `"erasableSyntaxOnly": true`, `"noEmit": true`) so `npx tsc --noEmit` verifies every `.ts` file strictly before Node 24 runs them via native type-stripping.
   - Use `.mjs` for the Node-only CLI (`packages/engine/bin/parity-cli.mjs`) and test harness (`packages/engine/tests/*.test.mjs`) to avoid needing `@types/node`.
   - Clean modular source under `packages/engine/src/`:
     - `rational.ts` — exact reduced `Rational` (`bigint` intermediates, `|p| <= Int64.max`, `1 <= q <= Int64.max`, canonical decimal string JSON)
     - `rng.ts` — exact 64-bit unsigned SplitMix64, rejection-sampled `nextBelow(n)`, descending Fisher-Yates
     - `solver.ts` — exhaustive solver (both operand orientations), signed structural normal form (`A2`), AST-preserving minimal-parens formatter (`A3`), 5-factor difficulty classifier (`1/2/3` dots)
     - `reducer.ts` — immutable tile-merging state machine with exact error precedence (`A4`) and monotonic `revision`
     - `parser.ts` — strict left-associative parser, 128-byte cap, Unicode operator aliases, exact error precedence (`A5`)
     - `hints.ts` — structured 3-tier tournament hints (`A6`)
     - `decks.ts` — `classic_1_9`, `playing_cards_a10`, `playing_cards_ak` (`A7`)
     - `bots.ts` — exact decision-table non-LLM bot simulator + replayable execution steps (`A8`)
     - `telemetry.ts` — strict record validation, exact `{ solved, attempts }` solve rates, floor-average medians, integer cross-multiplied drift flags (`A9`)
     - `json.ts` — deterministic canonical JSON serializer (`A10`)
     - `index.ts` — barrel exports

2. **Zero-Dependency Swift 6 Package (`apple/Better24Engine/`):**
   - `Package.swift` pinning **`swift-tools-version: 6.0`**, `.swiftLanguageMode(.v6)` on every target, platforms `.iOS(.v17), .macOS(.v14)`, zero external Swift dependencies.
   - Custom signed 128-bit arithmetic helper (`Int128Helper.swift`) built from Swift `Int64`/`UInt64` full-width ops so `.iOS(.v17)` / `.macOS(.v14)` builds cleanly without requiring iOS 18's `Int128`.
   - Modular `Sources/Better24Engine/` files mirroring every TypeScript module cleanly (`Rational.swift`, `Int128Helper.swift`, `SplitMix64.swift`, `Solver.swift`, `Reducer.swift`, `ExpressionParser.swift`, `Hints.swift`, `Decks.swift`, `Bots.swift`, `Telemetry.swift`, `CanonicalJSON.swift`).
   - Executable CLI target `Better24ParityCLI` (`Sources/Better24ParityCLI/main.swift`) producing byte-identical canonical JSON to `packages/engine/bin/parity-cli.mjs`.
   - Comprehensive Swift 6 test suite (`Tests/Better24EngineTests/`) runnable via `swift test`.

3. **Independent Cross-Language Parity & Completeness Gate (`tests/check_parity.py` + `Makefile`):**
   - Runs both TypeScript CLI and Swift CLI on the exact same test manifest and requires **byte-for-byte identical canonical JSON output (`0` diffs)**:
     1. **All 495 Classic `1–9` hands**, emitting **EVERY canonical solution representative** (`solutions` array), all 5 difficulty metrics, `difficultyDots`, `preferredSolution`, and all 3 hint tiers.
     2. **100 dealt Playing-Card hands** (`50` from `playing_cards_a10` + `50` from `playing_cards_ak`, covering both `guaranteedSolvable: true` and `false`, plus deck exhaustion & empty-filter cases), emitting **every canonical solution representative** per hand.
     3. **Rational overflow & boundary vectors:** `M/2 + M/2 = M/1`, `M/1 + 1/1 -> OVERFLOW`, `(-M)/1 - 1/1 -> OVERFLOW`, `1/1 / 0/1 -> DIV_BY_ZERO`, zero normalization `0/5 -> 0/1`, negative denominator normalization `4/-6 -> -2/3`.
     4. **Canonical normalization edge cases:** `(7-3)*(8-2) == (3-7)*(2-8)`, `(7-3)*(2-8)` distinct sign, `4/(2/(3-3))` rejected as `DIV_BY_ZERO`, `8 * (3 / 2) * 2` round-trip AST preservation.
     5. **Pinned Reducer sequences:** `3,3,8,8` -> `8/3` -> `1/3` -> `24`, undo & ID reuse with monotonic `revision`, reset, dead-end, and every error precedence case (`INVALID_OP`, `TERMINAL_STATE`, `SAME_TILE`, `UNKNOWN_TILE`, `DIV_BY_ZERO`).
     6. **Pinned Parser vectors (40+ cases):** valid expressions, Unicode `× ÷ −`, `"1 2"` space-separated rejection, leading zero `"08"` rejection, 128-byte cap (`INPUT_TOO_LONG`), `EMPTY_INPUT`, `SYNTAX_ERROR`, `WRONG_NUMBERS` (including giant digit literal), and left-first postorder `DIV_BY_ZERO`.
     7. **Pinned SplitMix64 raw outputs** (first 64 unsigned decimal draws for seeds `0`, `1`, `42`, `18446744073709551615`), `nextBelow` rejection-sampling edge tests, and Fisher-Yates deck permutations.
     8. **Pinned Bot decision vectors (48+ cases):** all 4 skills × representative 1/2/3-dot, fraction-required, and unsolvable hands, verifying `executionSteps` replay through the reducer to `24/1`!
     9. **Pinned Telemetry vectors (10+ cases):** invalid record rejection, odd/even floor-average medians, pooled tier baseline, inclusive `4/5` and `5/4` integer drift boundaries, and `insufficient_data` (<5 solves or null baseline).
   - **Independent Python Verification (prevents shared TS+Swift bugs from passing!):**
     - Independently parses and evaluates **every single emitted canonical solution** across all 495 Classic + 100 dealt hands using Python `fractions.Fraction`, proving exact `== 24` and exact literal multiset match.
     - Independently enumerates legal binary trees in Python across all 495 Classic hands to cross-check completeness (`404` solvable / `91` unsolvable), `requiresFraction`, `requiresNegative`, `addMulOnlySolvable`, `minComplexityScore`, `difficultyDots`, and representative count!
     - Asserts independently computed expected outputs on pinned vectors for rational bounds, reducer, parser, SplitMix64, hints, bots, and telemetry.
   - Root `Makefile` targets (using `python3 -B`):
     - `make test-ts` (`tsc --noEmit` + `node --test`)
     - `make test-swift` (`swift test`)
     - `make test-parity` (`python3 -B tests/check_parity.py`)
     - `make test-all` (`test-ts` + `test-swift` + `test-parity`)

4. **Phase 0 Report (`docs/PHASE0-REPORT.md`):**
   - Exact difficulty distribution table across all 495 Classic `1–9` hands (`1-dot`, `2-dot`, `3-dot`, `unsolvable`), representative sample hands from each tier, solver execution timings (TS + Swift), complete dependency & license inventory, and exact gate outputs.

---

## 3. Definition of Done (Phase 0)

- **Outcome:** Canonical TypeScript and Swift 6 mathematical engines implementing 100% of `docs/ENGINE-CONTRACT.md` (`A1–A10`) with zero external runtime dependencies and verified `0`-diff byte-identical cross-language parity.
- **Accountable Owner:** Chief of Staff (Gemini 4 Neon High), supervised by Sol 6.2 High.
- **Acceptance Authority:** Independent read-only code & execution review by **Opus 5.5 High** (`VERDICT: ACCEPTED`), plus clean post-merge `make test-all` on `main`.
- **Mandatory Verification Checks:**
  1. `make test-ts`: `tsc --noEmit` (strict `NodeNext`, `erasableSyntaxOnly`) exits `0` + `node --test` passes with `0` failures.
  2. `make test-swift`: `swift test` under Swift 6 strict concurrency exits `0` with `0` warnings and `0` failures.
  3. `make test-parity`: byte-identical canonical JSON across TS and Swift (`0` diffs), independent Python `Fraction` soundness & completeness audit passes across all 495 Classic + 100 dealt hands (`404` solvable / `91` unsolvable), and every pinned independent vector passes.
  4. Zero runtime dependencies in `packages/engine` (`package-lock.json` audited, `typescript` dev-only Apache-2.0) and zero dependencies in `apple/Better24Engine`.
- **Execution Limits:** Work in isolated Git worktree `/Users/lee/worktrees/better24/phase0-engine` (branch `phase0/math-engine`); retire cleanly on merge (D957). D327 convergence rules apply (up to 2 remediation rounds if Opus returns blocking findings).
