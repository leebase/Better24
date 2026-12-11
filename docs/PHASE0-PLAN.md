# Better24 — Phase 0 Implementation Plan: Canonical Math Engine & Cross-Language Parity Gate

**Author / Planner:** Chief of Staff (Gemini 4 Neon High)  
**Supervisor:** Sol 6.2 High *(pending supervisor review)*  
**Implementation:** Gemini 4 Hydrogen High  
**Independent Reviewer:** Opus 5.5 High  
**Repository:** Better24 (`main`)  
**License:** Apache License, Version 2.0 (`LICENSE`)

---

## 1. Objective & Scope

Build and independently verify the **canonical Better24 mathematical engine** in **both TypeScript (`packages/engine`) and Swift 6 (`apple/Better24Engine`)** against `docs/ENGINE-CONTRACT.md`, proving **`0` behavioral diffs** across all **495** Classic `1–9` 4-number combinations, **100** seeded Playing-Card deals (`A–10` and `A–K`), tile-merging reductions, strict expression parsing/verification, 3-tier tournament hints, deterministic non-LLM bots, and anonymous solve-time telemetry aggregation.

**Explicitly Out of Scope for Phase 0:**
- Web UI, WebSocket server, and Docker container (Phase 1).
- SwiftUI iOS / iPadOS / Apple Silicon Mac UI and Xcode app project (Phase 2).
- Any live deployment to `192.168.8.10`.

---

## 2. Deliverables

1. **Zero-Dependency TypeScript Engine (`packages/engine/`):**
   - `package.json` (`"type": "module"`, zero runtime `dependencies`, minimal `devDependencies` — only `typescript` if needed, or even pure Node 24 native type-stripping / strict `tsc --noEmit` — record exact devDependency license audit if any npm package is installed!).
   - Clean modular source under `packages/engine/src/`:
     - `rational.ts` — exact reduced `Rational` (`bigint` with checked `int64` bounds & `DIV_BY_ZERO` safety)
     - `rng.ts` — exact 64-bit unsigned SplitMix64 PRNG
     - `solver.ts` — exhaustive solver, Canonical AST deduplication, minimal-parens formatter, 5-factor difficulty classifier (`1/2/3` dots)
     - `reducer.ts` — immutable tile-merging state machine (`applyStep`, `undoStep`, `reset`)
     - `parser.ts` — strict expression parser & exact multiset verifier (ASCII + Unicode `× ÷ −`)
     - `hints.ts` — 3-tier tournament-style hint generator
     - `decks.ts` — `classic_1_9` (495 universe + red 6/9 metadata), `playing_cards_a10`, `playing_cards_ak`
     - `bots.ts` — deterministic non-LLM bot simulator (`easy | medium | hard | master`)
     - `telemetry.ts` — anonymous `SolveRecord` & deterministic median/drift aggregator
     - `index.ts` — clean barrel exports
   - `packages/engine/bin/parity-cli.mjs` (or `.ts`) — deterministic CLI outputting canonical JSON for the full parity suite.
   - Unit tests (`packages/engine/tests/*.test.ts`) runnable via `node --test` (zero third-party test frameworks required!).

2. **Zero-Dependency Swift 6 Package (`apple/Better24Engine/`):**
   - `Package.swift` (Swift 6 strict concurrency, platforms `.iOS(.v17), .macOS(.v14)` — zero external Swift packages).
   - Matching clean modular source under `apple/Better24Engine/Sources/Better24Engine/`:
     - `Rational.swift`, `SplitMix64.swift`, `Solver.swift`, `Reducer.swift`, `ExpressionParser.swift`, `Hints.swift`, `Decks.swift`, `Bots.swift`, `Telemetry.swift`.
   - Executable parity CLI target `Better24ParityCLI` (`Sources/Better24ParityCLI/main.swift`) producing the exact same canonical JSON schema as TypeScript.
   - Comprehensive `XCTest` / `Swift Testing` unit test suite (`Tests/Better24EngineTests/`), executed via `swift test`.

3. **Cross-Language Golden Differential Parity Gate (`tests/check_parity.py` + root `Makefile`):**
   - Runs both TypeScript CLI and Swift CLI on the **exact same test manifest**:
     1. All **495** Classic `1–9` unordered 4-tuples (`solvable`, `distinctSolutionCount`, `requiresFraction`, `requiresNegative`, `addMulOnlySolvable`, `minComplexityScore`, `difficultyDots`, `preferredSolution`, and all 3 hint tiers).
     2. **100** deterministic SplitMix64-dealt Playing-Card hands (`50` from `playing_cards_a10` + `50` from `playing_cards_ak`, both `guaranteedSolvable: true` and `false`).
     3. **30+** interactive tile-merging reduction sequences (including `3,3,8,8` -> `8/3` -> `1/3` -> `24`, undo/reset, division-by-zero rejection, duplicate-ID rejection, dead-end state).
     4. **40+** expression parser test cases (valid, Unicode operators, whitespace, nested parens, wrong-card-count, reused-card, digit concatenation `24` rejection, unary minus rejection, division by zero, unbalanced parens, overflow).
     5. **48** deterministic bot decision vectors (`4` skills × `12` representative 1/2/3-dot & fraction hands with pinned seeds).
     6. **10** deterministic telemetry aggregation vectors (odd/even medians, drift classification, insufficient-data handling).
     7. **SplitMix64** first 64 raw `uint64` outputs for pinned seeds (`0`, `1`, `42`, `2^64-1`).
   - Asserts **100% byte/field-identical JSON equality** (`0` diffs) AND verifies expected sanity invariants:
     - Classic `1–9` solvable count matches mathematically known value (`404` solvable / `91` unsolvable out of `495`).
     - Known hard fraction traps (`3,3,8,8`, `1,3,4,6`, `1,4,5,6`, `1,5,5,5`) are all `solvable == true`, `requiresFraction == true`, `difficultyDots == 3`.
     - Known easy hands (`1,1,4,6`, `1,1,3,8`, `2,3,4,6`) are `difficultyDots == 1`.
     - Known unsolvable hands (`1,1,1,1`, `1,1,1,2`, `9,9,9,9`) are `solvable == false`, `difficultyDots == null`.
   - Root `Makefile` targets:
     - `make test-ts`
     - `make test-swift`
     - `make test-parity`
     - `make test-all`

4. **Phase 0 Report (`docs/PHASE0-REPORT.md`):**
   - Exact difficulty distribution table across all 495 Classic `1–9` hands (`1-dot`, `2-dot`, `3-dot`, `unsolvable`), sample hands from each tier, solver performance timings (TS + Swift), dependency license check (`0` external runtime dependencies), and full test output summary.

---

## 3. Definition of Done (Phase 0)

- **Outcome:** Canonical TypeScript and Swift 6 mathematical engines implementing 100% of `docs/ENGINE-CONTRACT.md` with zero external runtime dependencies and verified `0`-diff cross-language parity.
- **Accountable Owner:** Chief of Staff (Gemini 4 Neon High), supervised by Sol 6.2 High.
- **Acceptance Authority:** Independent read-only code & execution review by **Opus 5.5 High** (`VERDICT: ACCEPTED`), plus clean post-merge `make test-all` on `main`.
- **Mandatory Verification Checks:**
  1. `make test-ts` passes with zero errors/warnings (strict TypeScript typecheck + full Node 24 test suite).
  2. `make test-swift` passes with zero errors/warnings (`swift test` under Swift 6 strict concurrency).
  3. `make test-parity` passes with **`0` diffs** across all 495 Classic `1–9` hands, 100 playing-card hands, reducer sequences, parser edge cases, hints, bots, SplitMix64 outputs, and telemetry vectors.
  4. Independent mathematical verification: every returned solution across all 404 solvable `1–9` hands and 100 playing-card hands is independently re-parsed and re-evaluated in Python `fractions.Fraction` inside `tests/check_parity.py` to prove soundness (`== 24`) and exact multiset card usage!
  5. Zero external runtime dependencies in both `packages/engine` and `apple/Better24Engine` (clean Apache-2.0 provenance).
- **Execution Limits:** Work in isolated Git worktree `/Users/lee/worktrees/better24/phase0-engine` (branch `phase0/math-engine`); retire cleanly on merge (D957). D327 convergence rules apply (up to 2 remediation rounds if Opus returns blocking findings).
