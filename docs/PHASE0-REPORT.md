# Better24 — Phase 0 Report: Canonical Math Engine & Cross-Language Parity Gate

**Implementation:** Gemini 4 Hydrogen High  
**Branch:** `phase0/math-engine`  
**Contract:** `docs/ENGINE-CONTRACT.md` (`A1–A10`) & `docs/PHASE0-PLAN.md`

---

## 1. Deliverables Summary

1. **TypeScript Engine (`packages/engine/`):**
   - Pinned `node >= 24.0.0`, `"type": "module"`, zero runtime `dependencies`, strict `tsconfig.json` (`NodeNext`, `strict: true`, `noUncheckedIndexedAccess: true`, `exactOptionalPropertyTypes: true`, `erasableSyntaxOnly: true`, `noEmit: true`).
   - Modules under `packages/engine/src/`: `rational.ts`, `rng.ts`, `solver.ts`, `reducer.ts`, `parser.ts`, `hints.ts`, `decks.ts`, `bots.ts`, `telemetry.ts`, `json.ts`, `index.ts`.
   - Zero-`@types/node` `.mjs` CLI (`packages/engine/bin/parity-cli.mjs`) and test suite (`packages/engine/tests/engine.test.mjs`).

2. **Swift 6 Package (`apple/Better24Engine/`):**
   - `Package.swift` with `swift-tools-version: 6.0`, `.swiftLanguageMode(.v6)` on every target, `.iOS(.v17), .macOS(.v14)`, zero external dependencies, zero compiler warnings.
   - Modules under `apple/Better24Engine/Sources/Better24Engine/`: `Int128Helper.swift` (`U128`/`S128` via `UInt64.multipliedFullWidth` & `addingReportingOverflow` without iOS 18-only `Int128`), `Rational.swift`, `SplitMix64.swift`, `Solver.swift`, `Reducer.swift`, `ExpressionParser.swift`, `Hints.swift`, `Decks.swift`, `Bots.swift`, `Telemetry.swift`, `CanonicalJSON.swift`.
   - Executable CLI `Better24ParityCLI` (`Sources/Better24ParityCLI/main.swift`) and Swift Testing suite (`Tests/Better24EngineTests/Better24EngineTests.swift`).

3. **Cross-Language Parity & Completeness Gate (`tests/check_parity.py` & `Makefile`):**
   - Targets: `make test-ts`, `make test-swift`, `make test-parity`, `make test-all` (running Python with `python3 -B` so zero `__pycache__` files are created).
   - Verifies byte-for-byte identical canonical JSON (`0` diffs) across **177** top-level vector commands (covering all **495** Classic `1–9` hands with **1,297** canonical solution representatives and all 3 hint tiers, **207** dealt Playing-Card hands across `playing_cards_a10` and `playing_cards_ak`, Rational boundaries, Canonical AST normalization edge cases, Reducer sequences, 44 strict Parser vectors, SplitMix64 raw draws & `nextBelow`, 60 Bot simulation vectors with 31 reducer replays to `24/1`, and 12 Telemetry validation/median/drift vectors).
   - Independent Python `fractions.Fraction` verification parses, evaluates, and round-trips every emitted solution across all 495 Classic and 207 dealt Playing-Card hands, and independently enumerates all 495 Classic hands to cross-check completeness and difficulty classifications.

---

## 2. Classic `1–9` 495-Hand Difficulty Distribution

Total unordered 4-tuples $(1 \le a \le b \le c \le d \le 9)$: **495**  
Solvable: **404** (`81.62%`) | Unsolvable: **91** (`18.38%`) | Total Canonical Solution Representatives: **1,297**

| Difficulty Tier | Count | % of 495 | % of 404 Solvable | Sample Hands (`handKey`, `distinctSolutions`, `minComplexityScore`, `preferredSolution`) |
|---|---:|---:|---:|---|
| **1-Dot (Easy)** | **186** | 37.58% | 46.04% | `1,1,1,8` (1 sol, score `3`, `(1 + (1 + 1)) * 8`)<br>`2,2,4,6` (8 sols, score `3`, `(2 + (4 + 6)) * 2`)<br>`6,6,6,6` (2 sols, score `3`, `6 + (6 + (6 + 6))`) |
| **2-Dot (Medium)** | **195** | 39.39% | 48.27% | `1,1,2,9` (1 sol, score `4`, `(1 + 2) * (9 - 1)`)<br>`3,3,6,6` (1 sol, score `5`, `(6 + 6 / 3) * 3`)<br>`7,8,8,9` (1 sol, score `4`, `(9 - 7) * 8 + 8`) |
| **3-Dot (Hard)** | **23** | 4.65% | 5.69% | `3,3,8,8` (1 sol, score `18`, `requiresFraction`, `8 / (3 - 8 / 3)`)<br>`1,5,5,5` (1 sol, score `14`, `requiresFraction`, `(5 - 1 / 5) * 5`)<br>`1,3,4,6` (1 sol, score `18`, `requiresFraction`, `6 / (1 - 3 / 4)`)<br>`4,5,5,7` (1 sol, score `8`, `(7 - 5 / 5) * 4`) |
| **Unsolvable (`null`)** | **91** | 18.38% | — | `1,1,1,1`, `2,7,7,9`, `9,9,9,9` |

---

## 3. Execution Timings & Verification Results

Observed during `make test-parity` full 177-vector parity run (all 495 Classic hands + 207 Playing-Card hands + boundary/reducer/parser/RNG/bot/telemetry vectors):
- **TypeScript CLI (`node packages/engine/bin/parity-cli.mjs`):** `0.507s`
- **Swift 6 Release CLI (`Better24ParityCLI`):** `0.2804s`
- **Parity Diffs:** `0` across all 177 vector lines
- **Swift 6 Build Warnings:** `0`

---

## 4. Dependency & License Audit

- **Runtime Dependencies (`packages/engine`):** **0** (`"dependencies"` absent; `"type": "module"`, `"engines": { "node": ">=24.0.0" }`).
- **Dev Dependencies (`packages/engine/package-lock.json`):**
  - `typescript` (`7.0.2`, `Apache-2.0`, `"dev": true`, zero third-party transitive dependencies; only `@typescript/typescript-*` native platform packages, all `Apache-2.0`).
- **Swift Package Dependencies (`apple/Better24Engine/Package.swift`):** **0** external dependencies (`swift-tools-version: 6.0`).
- **Repository License:** Apache License, Version 2.0 (`LICENSE`).
