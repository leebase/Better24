import Testing
@testable import Better24Engine

@Test func rationalBoundsAndNormalization() throws {
    #expect(try Rational.make(0, 5) == Rational.zero)
    let neg = try Rational.make(4, -6)
    #expect(neg.num == -2 && neg.den == 3)
    #expect(neg.displayString == "-2/3")

    let halfM = try Rational.make(Int64.max, 2)
    let sumM = try Rational.add(halfM, halfM)
    #expect(sumM.num == Int64.max && sumM.den == 1)

    #expect(throws: EngineError(.overflow)) {
        _ = try Rational.add(Rational.make(Int64.max, 1), Rational.make(1, 1))
    }
    #expect(throws: EngineError(.overflow)) {
        _ = try Rational.sub(Rational.make(-Int64.max, 1), Rational.make(1, 1))
    }
    #expect(throws: EngineError(.overflow)) {
        _ = try Rational.make(Int64.min, 1)
    }
    #expect(throws: EngineError(.divByZero)) {
        _ = try Rational.div(Rational.make(1, 1), Rational.zero)
    }
}

@Test func canonicalizationAndFormatting() throws {
    let a = try canonicalizeAst(parseNormalizedExpr("(7 - 3) * (8 - 2)"))
    let b = try canonicalizeAst(parseNormalizedExpr("(3 - 7) * (2 - 8)"))
    let c = try canonicalizeAst(parseNormalizedExpr("(7 - 3) * (2 - 8)"))

    #expect(a.canonicalKey == "+:P([S([L(7)]|[L(3)]),S([L(8)]|[L(2)])]|[])")
    #expect(a.canonicalKey == b.canonicalKey)
    #expect(c.canonicalKey == "-:P([S([L(7)]|[L(3)]),S([L(8)]|[L(2)])]|[])")

    #expect(throws: EngineError(.divByZero)) {
        _ = try canonicalizeAst(parseNormalizedExpr("4 / (2 / (3 - 3))"))
    }

    let ast = try parseNormalizedExpr("8 * (3 / 2) * 2")
    let formatted = formatAst(ast)
    #expect(formatted == "8 * (3 / 2) * 2")
    #expect(try parseNormalizedExpr(formatted) == ast)
}

@Test func solverAll495AndHardHand() throws {
    let all = getAllClassic495Analyses()
    #expect(all.count == 495)
    #expect(all.filter(\.solvable).count == 404)
    #expect(all.filter { !$0.solvable }.count == 91)

    let hard = try solveHand([3, 3, 8, 8])
    #expect(hard.solvable)
    #expect(hard.requiresFraction == true)
    #expect(hard.difficultyDots == 3)
    #expect(hard.preferredSolution?.expr == "8 / (3 - 8 / 3)")
}

@Test func reducerStateMachineAndPrecedence() throws {
    var s = try createReducerState([3, 3, 8, 8])
    s = try applyStep(s, leftTileId: 2, op: .div, rightTileId: 0)
    s = try applyStep(s, leftTileId: 1, op: .sub, rightTileId: 4)
    s = try applyStep(s, leftTileId: 3, op: .div, rightTileId: 5)
    #expect(s.status == .solved)
    #expect(s.revision == 3)

    #expect(throws: EngineError(.terminalState)) {
        _ = try applyStep(s, leftTileId: 6, op: .add, rightTileId: 6)
    }
    #expect(throws: EngineError(.invalidOp)) {
        _ = try applyStep(s, leftTileId: 6, opRaw: "pow", rightTileId: 6)
    }

    s = undoStep(s)
    #expect(s.status == .inProgress)
    #expect(s.nextTileId == 6)
    #expect(s.revision == 4)

    #expect(throws: EngineError(.sameTile)) {
        _ = try applyStep(s, leftTileId: 0, op: .add, rightTileId: 0)
    }
    #expect(throws: EngineError(.unknownTile)) {
        _ = try applyStep(s, leftTileId: 0, op: .add, rightTileId: 99)
    }

    s = resetReducerState(s)
    #expect(s.tiles.count == 4)
    #expect(s.nextTileId == 4)
    #expect(s.revision == 5)
    #expect(undoStep(s).revision == 5)
}

@Test func parserStrictValidation() throws {
    let ok = try verifyExpression([3, 3, 8, 8], "8 ÷ (3 − 8 ÷ 3)")
    #expect(ok.equals24)
    #expect(ok.normalizedExpr == "8 / (3 - 8 / 3)")

    #expect(throws: EngineError(.invalidHand)) {
        _ = try verifyExpression([1, 2, 3, 25], "1+2+3+25")
    }
    #expect(throws: EngineError(.inputTooLong)) {
        _ = try verifyExpression([1, 2, 3, 4], String(repeating: "−", count: 43))
    }
    #expect(throws: EngineError(.emptyInput)) {
        _ = try verifyExpression([1, 2, 3, 4], "   ")
    }
    #expect(throws: EngineError(.syntaxError)) {
        _ = try verifyExpression([1, 2, 3, 4], "\t")
    }
    #expect(throws: EngineError(.syntaxError)) {
        _ = try verifyExpression([1, 2, 3, 4], "1 2 + 3 + 4")
    }
    #expect(throws: EngineError(.syntaxError)) {
        _ = try verifyExpression([1, 2, 3, 8], "08 + 1 + 2 + 3")
    }
    #expect(throws: EngineError(.wrongNumbers)) {
        _ = try verifyExpression([1, 2, 3, 4], "99999999999999999999999 + 1 + 2 + 3")
    }
    #expect(throws: EngineError(.divByZero)) {
        _ = try verifyExpression([3, 3, 4, 2], "4 / (2 / (3 - 3))")
    }
}

@Test func hintsDecksBotsTelemetryAndRng() throws {
    let analysis = try solveHand([3, 3, 8, 8])
    if case let .lastStepOp(_, msg) = try getHint(analysis, tier: .one) {
        #expect(msg == "Final step uses division (÷)")
    } else {
        Issue.record("Expected lastStepOp")
    }
    if case let .firstStep(_, _, _, _, msg) = try getHint(analysis, tier: .two) {
        #expect(msg == "Try combining 8 ÷ 3 = 8/3")
    } else {
        Issue.record("Expected firstStep")
    }
    if case let .fullSolution(_, _, msg) = try getHint(analysis, tier: .three) {
        #expect(msg == "8 / (3 - 8 / 3) = 24 (1 distinct solution)")
    } else {
        Issue.record("Expected fullSolution")
    }

    let classic = try dealClassicDeck(seed: 42, difficultyFilter: .dots(3), limit: 5)
    #expect(classic.hands.count == 5)
    #expect(!classic.exhausted)

    let a10 = try dealPlayingCardDeck(deckType: .playingCardsA10, seed: 123, guaranteedSolvable: true)
    #expect(a10.exhausted)
    #expect(a10.hands.allSatisfy { $0.analysis.solvable })

    let bot = try simulateBotDecision(seed: 1, hand: [3, 3, 8, 8], skillLevel: .master)
    if bot.willSolve {
        var state = try createReducerState([3, 3, 8, 8])
        for step in bot.executionSteps {
            state = try applyStep(state, leftTileId: step.leftTileId, op: step.op, rightTileId: step.rightTileId)
        }
        #expect(state.status == .solved)
    }

    var records: [SolveRecord] = []
    for _ in 0..<5 {
        records.append(SolveRecord(handKey: "1,2,3,4", deckType: .classic1to9, mathDots: 1, solveMs: 1000, hintsUsed: 0, solved: true))
    }
    for _ in 0..<5 {
        records.append(SolveRecord(handKey: "2,2,2,3", deckType: .classic1to9, mathDots: 1, solveMs: 2000, hintsUsed: 1, solved: true))
    }
    let summary = try summarizeTelemetry(records)
    #expect(summary.tiers.first?.medianSolveMs == 1500)
    #expect(summary.hands[0].drift == .easierThanMath)
    #expect(summary.hands[1].drift == .harderThanMath)

    var rng = SplitMix64(seed: 0)
    #expect(rng.nextU64() == 16_294_208_416_658_607_535)
}

@Test func phase1HardeningN1toN7() throws {
    // N1: raw |x| <= Int64.max before reduction with syntax -> DIV_BY_ZERO -> OVERFLOW
    let pow129 = "680564733841876926926749214863536422912"
    let pow67 = "147573952589676412928"
    let doubleMax = "18446744073709551614"
    #expect(throws: EngineError(.overflow)) {
        _ = try Rational.parseStrings(pow129, pow67)
    }
    #expect(throws: EngineError(.divByZero)) {
        _ = try Rational.parseStrings(pow129, "0")
    }
    #expect(throws: EngineError(.overflow)) {
        _ = try Rational.parseStrings(doubleMax, "2")
    }
    #expect {
        _ = try Rational.parseStrings("+5", "0")
    } throws: { err in
        (err as? EngineError)?.code == .invalidArgument
    }

    // N2-N3: strict unsigned seed grammar & nextBelow 1...UInt64.max
    for bad in ["", "+5", "-0", "0x10", " 42 ", "01", "18446744073709551616"] {
        #expect {
            _ = try SplitMix64.parseSeed(bad)
        } throws: { err in
            (err as? EngineError)?.code == .invalidArgument
        }
    }
    var rng = SplitMix64(seed: try SplitMix64.parseSeed("18446744073709551615"))
    #expect(try rng.nextBelow(1) == 0)
    _ = try rng.nextBelow(UInt64.max)
    #expect {
        _ = try rng.nextBelow(0)
    } throws: { err in
        (err as? EngineError)?.code == .invalidArgument
    }

    // N4: MAX_SOLVE_MS = 2^53 - 1 across BOTH telemetry overloads
    let maxMs = 9_007_199_254_740_991
    let validRaw = RawSolveRecord(
        handKey: "1,2,3,4",
        deckType: "classic_1_9",
        mathDots: 1,
        solveMs: maxMs,
        hintsUsed: 0,
        solved: true
    )
    #expect(try validateSolveRecord(validRaw).solveMs == maxMs)
    let validRec = SolveRecord(
        handKey: "1,2,3,4",
        deckType: .classic1to9,
        mathDots: 1,
        solveMs: maxMs,
        hintsUsed: 0,
        solved: true
    )
    #expect(try validateSolveRecord(validRec).solveMs == maxMs)

    let badRaw = RawSolveRecord(
        handKey: "1,2,3,4",
        deckType: "classic_1_9",
        mathDots: 1,
        solveMs: maxMs + 1,
        hintsUsed: 0,
        solved: true
    )
    #expect(throws: EngineError(.invalidTelemetryRecord)) {
        _ = try validateSolveRecord(badRaw)
    }
    let badRec = SolveRecord(
        handKey: "1,2,3,4",
        deckType: .classic1to9,
        mathDots: 1,
        solveMs: maxMs + 1,
        hintsUsed: 0,
        solved: true
    )
    #expect(throws: EngineError(.invalidTelemetryRecord)) {
        _ = try validateSolveRecord(badRec)
    }

    // N6: compareAscii must not use Unicode-normalized == shortcut
    #expect(compareAscii("\u{212A}", "K") > 0)
    #expect(compareAscii("K", "\u{212A}") < 0)
    #expect(compareAscii("\u{212A}", "\u{212A}") == 0)

    // N7: negative additive sum swaps full bags including zero-valued terms
    let neg = try canonicalizeAst(parseNormalizedExpr("((3 - 3) * 4 + 2) - 8"))
    let pos = try canonicalizeAst(parseNormalizedExpr("8 - ((3 - 3) * 4 + 2)"))
    #expect(neg.canonicalKey == "-:S([L(8)]|[L(2),P([L(4),S([L(3)]|[L(3)])]|[])])")
    #expect(pos.canonicalKey == "+:S([L(8),P([L(4),S([L(3)]|[L(3)])]|[])]|[L(2)])")
}
