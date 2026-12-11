import Foundation

public enum CanonicalJSON {
    public static func encodeString(_ s: String) -> String {
        var out = "\""
        out.reserveCapacity(s.utf8.count + 2)
        for scalar in s.unicodeScalars {
            switch scalar.value {
            case 0x22: out += "\\\""
            case 0x5C: out += "\\\\"
            case 0x08: out += "\\b"
            case 0x0C: out += "\\f"
            case 0x0A: out += "\\n"
            case 0x0D: out += "\\r"
            case 0x09: out += "\\t"
            case 0x00..<0x20:
                let hex = String(scalar.value, radix: 16, uppercase: false)
                out += hex.count == 1 ? "\\u000\(hex)" : "\\u00\(hex)"
            default:
                out.unicodeScalars.append(scalar)
            }
        }
        out += "\""
        return out
    }

    private static func jsonBool(_ b: Bool) -> String {
        b ? "true" : "false"
    }

    private static func jsonNullableInt(_ n: Int?) -> String {
        n.map(String.init) ?? "null"
    }

    private static func jsonNullableBool(_ b: Bool?) -> String {
        b.map(jsonBool) ?? "null"
    }

    public static func serializeRational(_ r: Rational) -> String {
        "{\"num\":\(encodeString(String(r.num))),\"den\":\(encodeString(String(r.den)))}"
    }

    public static func serializeSolutionSummary(_ s: SolutionSummary) -> String {
        "{\"canonicalKey\":\(encodeString(s.canonicalKey))," +
            "\"expr\":\(encodeString(s.expr))," +
            "\"complexityScore\":\(s.complexityScore)," +
            "\"hasFraction\":\(jsonBool(s.hasFraction))," +
            "\"hasNegative\":\(jsonBool(s.hasNegative))," +
            "\"usesDiv\":\(jsonBool(s.usesDiv))," +
            "\"addMulOnly\":\(jsonBool(s.addMulOnly))}"
    }

    public static func serializeHandAnalysis(_ a: HandAnalysis) -> String {
        let handJson = "[\(a.hand.map(String.init).joined(separator: ","))]"
        let prefJson = a.preferredSolution.map(serializeSolutionSummary) ?? "null"
        let solsJson = "[\(a.solutions.map(serializeSolutionSummary).joined(separator: ","))]"
        return "{\"hand\":\(handJson)," +
            "\"handKey\":\(encodeString(a.handKey))," +
            "\"solvable\":\(jsonBool(a.solvable))," +
            "\"distinctSolutionCount\":\(a.distinctSolutionCount)," +
            "\"requiresFraction\":\(jsonNullableBool(a.requiresFraction))," +
            "\"requiresNegative\":\(jsonNullableBool(a.requiresNegative))," +
            "\"addMulOnlySolvable\":\(jsonBool(a.addMulOnlySolvable))," +
            "\"minComplexityScore\":\(jsonNullableInt(a.minComplexityScore))," +
            "\"difficultyDots\":\(jsonNullableInt(a.difficultyDots))," +
            "\"preferredSolution\":\(prefJson)," +
            "\"solutions\":\(solsJson)}"
    }

    public static func serializeTile(_ t: Tile) -> String {
        "{\"id\":\(t.id)," +
            "\"value\":\(serializeRational(t.value))," +
            "\"expr\":\(encodeString(t.expr))," +
            "\"prec\":\(t.prec)," +
            "\"isDerived\":\(jsonBool(t.isDerived))}"
    }

    public static func serializeHistoryEntry(_ h: HistoryEntry) -> String {
        let prevJson = "[\(h.previousTiles.map(serializeTile).joined(separator: ","))]"
        return "{\"leftTileId\":\(h.leftTileId)," +
            "\"rightTileId\":\(h.rightTileId)," +
            "\"op\":\(encodeString(h.op.rawValue))," +
            "\"resultTile\":\(serializeTile(h.resultTile))," +
            "\"previousTiles\":\(prevJson)}"
    }

    public static func serializeReducerState(_ s: ReducerState) -> String {
        let tilesJson = "[\(s.tiles.map(serializeTile).joined(separator: ","))]"
        let histJson = "[\(s.history.map(serializeHistoryEntry).joined(separator: ","))]"
        return "{\"tiles\":\(tilesJson)," +
            "\"nextTileId\":\(s.nextTileId)," +
            "\"history\":\(histJson)," +
            "\"revision\":\(s.revision)," +
            "\"status\":\(encodeString(s.status.rawValue))}"
    }

    public static func serializeVerifyResult(_ v: VerifyResult) -> String {
        "{\"ok\":true," +
            "\"value\":\(serializeRational(v.value))," +
            "\"equals24\":\(jsonBool(v.equals24))," +
            "\"canonicalKey\":\(encodeString(v.canonicalKey))," +
            "\"normalizedExpr\":\(encodeString(v.normalizedExpr))}"
    }

    public static func serializeHint(_ h: HintResult) -> String {
        switch h {
        case let .unsolvable(tier):
            return "{\"solvable\":false," +
                "\"tier\":\(tier)," +
                "\"kind\":\"unsolvable\"," +
                "\"message\":\(encodeString("No solution exists for this hand."))}"
        case let .lastStepOp(op, message):
            return "{\"solvable\":true," +
                "\"tier\":1," +
                "\"kind\":\"last_step_op\"," +
                "\"op\":\(encodeString(op.rawValue))," +
                "\"message\":\(encodeString(message))}"
        case let .firstStep(left, op, right, result, message):
            return "{\"solvable\":true," +
                "\"tier\":2," +
                "\"kind\":\"first_step\"," +
                "\"left\":\(serializeRational(left))," +
                "\"op\":\(encodeString(op.rawValue))," +
                "\"right\":\(serializeRational(right))," +
                "\"result\":\(serializeRational(result))," +
                "\"message\":\(encodeString(message))}"
        case let .fullSolution(expr, distinctSolutionCount, message):
            return "{\"solvable\":true," +
                "\"tier\":3," +
                "\"kind\":\"full_solution\"," +
                "\"expr\":\(encodeString(expr))," +
                "\"distinctSolutionCount\":\(distinctSolutionCount)," +
                "\"message\":\(encodeString(message))}"
        }
    }

    private static func serializeClassicSlot(_ s: ClassicSlot) -> String {
        "{\"value\":\(s.value)," +
            "\"redHighlight\":\(jsonBool(s.redHighlight))," +
            "\"rotationDeg\":\(s.rotationDeg)}"
    }

    public static func serializeClassicDealtHand(_ h: ClassicDealtHand) -> String {
        let handJson = "[\(h.hand.map(String.init).joined(separator: ","))]"
        let slotsJson = "[\(h.slots.map(serializeClassicSlot).joined(separator: ","))]"
        return "{\"hand\":\(handJson)," +
            "\"handKey\":\(encodeString(h.handKey))," +
            "\"slots\":\(slotsJson)," +
            "\"analysis\":\(serializeHandAnalysis(h.analysis))}"
    }

    public static func serializeClassicDealResult(_ r: DeckDealResult<ClassicDealtHand>) -> String {
        let handsJson = "[\(r.hands.map(serializeClassicDealtHand).joined(separator: ","))]"
        return "{\"hands\":\(handsJson),\"exhausted\":\(jsonBool(r.exhausted))}"
    }

    private static func serializePlayingCard(_ c: PlayingCard) -> String {
        "{\"id\":\(encodeString(c.id)),\"rank\":\(c.rank),\"suit\":\(encodeString(c.suit.rawValue))}"
    }

    public static func serializePlayingCardDealtHand(_ h: PlayingCardDealtHand) -> String {
        let cardsJson = "[\(h.cards.map(serializePlayingCard).joined(separator: ","))]"
        let handJson = "[\(h.hand.map(String.init).joined(separator: ","))]"
        return "{\"cards\":\(cardsJson)," +
            "\"hand\":\(handJson)," +
            "\"handKey\":\(encodeString(h.handKey))," +
            "\"analysis\":\(serializeHandAnalysis(h.analysis))}"
    }

    public static func serializePlayingCardDealResult(_ r: DeckDealResult<PlayingCardDealtHand>) -> String {
        let handsJson = "[\(r.hands.map(serializePlayingCardDealtHand).joined(separator: ","))]"
        return "{\"hands\":\(handsJson),\"exhausted\":\(jsonBool(r.exhausted))}"
    }

    private static func serializeExecutionStep(_ step: ExecutionStep) -> String {
        "{\"leftTileId\":\(step.leftTileId)," +
            "\"op\":\(encodeString(step.op.rawValue))," +
            "\"rightTileId\":\(step.rightTileId)}"
    }

    public static func serializeBotDecision(_ b: BotDecision) -> String {
        let chosenJson = b.chosenSolution.map(serializeSolutionSummary) ?? "null"
        let stepsJson = "[\(b.executionSteps.map(serializeExecutionStep).joined(separator: ","))]"
        return "{\"willSolve\":\(jsonBool(b.willSolve))," +
            "\"claimTimeMs\":\(b.claimTimeMs)," +
            "\"solveDurationMs\":\(b.solveDurationMs)," +
            "\"chosenSolution\":\(chosenJson)," +
            "\"executionSteps\":\(stepsJson)}"
    }

    private static func serializeSolveRate(_ sr: SolveRate) -> String {
        "{\"solved\":\(sr.solved),\"attempts\":\(sr.attempts)}"
    }

    private static func serializeTierSummary(_ t: TierSummary) -> String {
        "{\"deckType\":\(encodeString(t.deckType.rawValue))," +
            "\"mathDots\":\(t.mathDots)," +
            "\"attempts\":\(t.attempts)," +
            "\"solvedCount\":\(t.solvedCount)," +
            "\"solveRate\":\(serializeSolveRate(t.solveRate))," +
            "\"medianSolveMs\":\(jsonNullableInt(t.medianSolveMs))}"
    }

    private static func serializeHandSummary(_ h: HandSummary) -> String {
        "{\"deckType\":\(encodeString(h.deckType.rawValue))," +
            "\"mathDots\":\(h.mathDots)," +
            "\"handKey\":\(encodeString(h.handKey))," +
            "\"attempts\":\(h.attempts)," +
            "\"solvedCount\":\(h.solvedCount)," +
            "\"solveRate\":\(serializeSolveRate(h.solveRate))," +
            "\"medianSolveMs\":\(jsonNullableInt(h.medianSolveMs))," +
            "\"drift\":\(encodeString(h.drift.rawValue))}"
    }

    public static func serializeTelemetrySummary(_ t: TelemetrySummary) -> String {
        let tiersJson = "[\(t.tiers.map(serializeTierSummary).joined(separator: ","))]"
        let handsJson = "[\(t.hands.map(serializeHandSummary).joined(separator: ","))]"
        return "{\"tiers\":\(tiersJson),\"hands\":\(handsJson)}"
    }

    public static func serializeError(_ code: String) -> String {
        "{\"ok\":false,\"error\":\(encodeString(code))}"
    }
}
