import Better24Engine
import Foundation

private enum JSONVal: Sendable {
    case null
    case bool(Bool)
    case int(Int)
    case double(Double)
    case string(String)
    case array([JSONVal])
    case object([String: JSONVal])

    var stringValue: String? {
        if case let .string(s) = self { return s }
        return nil
    }

    var intValue: Int? {
        if case let .int(i) = self { return i }
        return nil
    }

    var boolValue: Bool? {
        if case let .bool(b) = self { return b }
        return nil
    }

    var arrayValue: [JSONVal]? {
        if case let .array(a) = self { return a }
        return nil
    }

    var objectValue: [String: JSONVal]? {
        if case let .object(o) = self { return o }
        return nil
    }
}

private struct MiniJSONParser {
    private let bytes: [UInt8]
    private var idx: Int = 0

    init(_ text: String) {
        self.bytes = Array(text.utf8)
    }

    mutating func parse() -> JSONVal? {
        skipWS()
        guard let v = parseValue() else { return nil }
        skipWS()
        return idx == bytes.count ? v : nil
    }

    private mutating func skipWS() {
        while idx < bytes.count {
            let b = bytes[idx]
            if b == 0x20 || b == 0x09 || b == 0x0A || b == 0x0D {
                idx += 1
            } else {
                break
            }
        }
    }

    private mutating func parseValue() -> JSONVal? {
        skipWS()
        guard idx < bytes.count else { return nil }
        switch bytes[idx] {
        case 0x7B: return parseObject()
        case 0x5B: return parseArray()
        case 0x22: return parseString().map { .string($0) }
        case 0x74:
            guard matchLiteral("true") else { return nil }
            return .bool(true)
        case 0x66:
            guard matchLiteral("false") else { return nil }
            return .bool(false)
        case 0x6E:
            guard matchLiteral("null") else { return nil }
            return .null
        default:
            return parseNumber()
        }
    }

    private mutating func matchLiteral(_ lit: String) -> Bool {
        let litBytes = Array(lit.utf8)
        guard idx + litBytes.count <= bytes.count else { return false }
        for i in 0..<litBytes.count {
            if bytes[idx + i] != litBytes[i] { return false }
        }
        idx += litBytes.count
        return true
    }

    private mutating func parseString() -> String? {
        guard idx < bytes.count, bytes[idx] == 0x22 else { return nil }
        idx += 1
        var utf8Buf: [UInt8] = []
        var result = ""

        func flushUTF8() {
            if !utf8Buf.isEmpty {
                result += String(decoding: utf8Buf, as: UTF8.self)
                utf8Buf.removeAll(keepingCapacity: true)
            }
        }

        while idx < bytes.count {
            let b = bytes[idx]
            if b == 0x22 {
                idx += 1
                flushUTF8()
                return result
            }
            if b == 0x5C {
                flushUTF8()
                idx += 1
                guard idx < bytes.count else { return nil }
                let esc = bytes[idx]
                idx += 1
                switch esc {
                case 0x22: result.append("\"")
                case 0x5C: result.append("\\")
                case 0x2F: result.append("/")
                case 0x62: result.append("\u{0008}")
                case 0x66: result.append("\u{000C}")
                case 0x6E: result.append("\n")
                case 0x72: result.append("\r")
                case 0x74: result.append("\t")
                case 0x75:
                    guard let cp1 = parseHex4() else { return nil }
                    if (0xD800...0xDBFF).contains(cp1) {
                        guard idx + 1 < bytes.count, bytes[idx] == 0x5C, bytes[idx + 1] == 0x75 else {
                            return nil
                        }
                        idx += 2
                        guard let cp2 = parseHex4(), (0xDC00...0xDFFF).contains(cp2) else {
                            return nil
                        }
                        let combined = 0x10000 + ((cp1 - 0xD800) << 10) + (cp2 - 0xDC00)
                        guard let us = UnicodeScalar(combined) else { return nil }
                        result.unicodeScalars.append(us)
                    } else {
                        guard let us = UnicodeScalar(cp1) else { return nil }
                        result.unicodeScalars.append(us)
                    }
                default:
                    return nil
                }
            } else {
                utf8Buf.append(b)
                idx += 1
            }
        }
        return nil
    }

    private mutating func parseHex4() -> UInt32? {
        guard idx + 4 <= bytes.count else { return nil }
        var val: UInt32 = 0
        for _ in 0..<4 {
            let b = bytes[idx]
            idx += 1
            val <<= 4
            if b >= 0x30 && b <= 0x39 {
                val |= UInt32(b - 0x30)
            } else if b >= 0x61 && b <= 0x66 {
                val |= UInt32(b - 0x61 + 10)
            } else if b >= 0x41 && b <= 0x46 {
                val |= UInt32(b - 0x41 + 10)
            } else {
                return nil
            }
        }
        return val
    }

    private mutating func parseNumber() -> JSONVal? {
        let start = idx
        var isFloat = false
        if bytes[idx] == 0x2D {
            idx += 1
        }
        guard idx < bytes.count, bytes[idx] >= 0x30 && bytes[idx] <= 0x39 else {
            return nil
        }
        while idx < bytes.count && bytes[idx] >= 0x30 && bytes[idx] <= 0x39 {
            idx += 1
        }
        if idx < bytes.count && bytes[idx] == 0x2E {
            isFloat = true
            idx += 1
            while idx < bytes.count && bytes[idx] >= 0x30 && bytes[idx] <= 0x39 {
                idx += 1
            }
        }
        if idx < bytes.count && (bytes[idx] == 0x65 || bytes[idx] == 0x45) {
            isFloat = true
            idx += 1
            if idx < bytes.count && (bytes[idx] == 0x2B || bytes[idx] == 0x2D) {
                idx += 1
            }
            while idx < bytes.count && bytes[idx] >= 0x30 && bytes[idx] <= 0x39 {
                idx += 1
            }
        }
        let numStr = String(decoding: bytes[start..<idx], as: UTF8.self)
        if isFloat {
            return Double(numStr).map { .double($0) }
        }
        if let intVal = Int(numStr) {
            return .int(intVal)
        }
        return Double(numStr).map { .double($0) }
    }

    private mutating func parseArray() -> JSONVal? {
        idx += 1
        skipWS()
        var arr: [JSONVal] = []
        if idx < bytes.count && bytes[idx] == 0x5D {
            idx += 1
            return .array(arr)
        }
        while true {
            guard let v = parseValue() else { return nil }
            arr.append(v)
            skipWS()
            guard idx < bytes.count else { return nil }
            if bytes[idx] == 0x5D {
                idx += 1
                return .array(arr)
            }
            guard bytes[idx] == 0x2C else { return nil }
            idx += 1
        }
    }

    private mutating func parseObject() -> JSONVal? {
        idx += 1
        skipWS()
        var dict: [String: JSONVal] = [:]
        if idx < bytes.count && bytes[idx] == 0x7D {
            idx += 1
            return .object(dict)
        }
        while true {
            skipWS()
            guard let key = parseString() else { return nil }
            skipWS()
            guard idx < bytes.count, bytes[idx] == 0x3A else { return nil }
            idx += 1
            guard let val = parseValue() else { return nil }
            dict[key] = val
            skipWS()
            guard idx < bytes.count else { return nil }
            if bytes[idx] == 0x7D {
                idx += 1
                return .object(dict)
            }
            guard bytes[idx] == 0x2C else { return nil }
            idx += 1
        }
    }
}

private func extractIntArray(_ val: JSONVal?) -> [Int]? {
    guard let arr = val?.arrayValue else { return nil }
    var out: [Int] = []
    out.reserveCapacity(arr.count)
    for item in arr {
        guard let i = item.intValue else { return nil }
        out.append(i)
    }
    return out
}

private func executeCommand(_ cmdObj: [String: JSONVal]) -> String {
    guard let cmd = cmdObj["cmd"]?.stringValue else {
        return CanonicalJSON.serializeError("INVALID_ARGUMENT")
    }
    do {
        switch cmd {
        case "rational_op":
            guard let aObj = cmdObj["a"]?.objectValue,
                  let bObj = cmdObj["b"]?.objectValue,
                  let aNum = aObj["num"]?.stringValue,
                  let aDen = aObj["den"]?.stringValue,
                  let bNum = bObj["num"]?.stringValue,
                  let bDen = bObj["den"]?.stringValue,
                  let opStr = cmdObj["op"]?.stringValue,
                  let op = Op(rawValue: opStr) else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            let a = try Rational.parseStrings(aNum, aDen)
            let b = try Rational.parseStrings(bNum, bDen)
            let res = try Rational.evalOp(a, op, b)
            return "{\"ok\":true,\"result\":\(CanonicalJSON.serializeRational(res))}"

        case "rational_norm":
            guard let numStr = cmdObj["num"]?.stringValue,
                  let denStr = cmdObj["den"]?.stringValue else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            let res = try Rational.parseStrings(numStr, denStr)
            return "{\"ok\":true,\"result\":\(CanonicalJSON.serializeRational(res))}"

        case "canonical_ast":
            guard let expr = cmdObj["expr"]?.stringValue else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            let ast = try parseNormalizedExpr(expr)
            let canon = try canonicalizeAst(ast)
            let normExpr = formatAst(ast)
            return "{\"ok\":true," +
                "\"value\":\(CanonicalJSON.serializeRational(canon.value))," +
                "\"canonicalKey\":\(CanonicalJSON.encodeString(canon.canonicalKey))," +
                "\"normalizedExpr\":\(CanonicalJSON.encodeString(normExpr))}"

        case "solve_hand":
            guard let hand = extractIntArray(cmdObj["hand"]) else {
                return CanonicalJSON.serializeError("INVALID_HAND")
            }
            let analysis = try solveHand(hand)
            if cmdObj["withHints"]?.boolValue == true {
                let h1 = CanonicalJSON.serializeHint(try getHint(analysis, tier: .one))
                let h2 = CanonicalJSON.serializeHint(try getHint(analysis, tier: .two))
                let h3 = CanonicalJSON.serializeHint(try getHint(analysis, tier: .three))
                return "{\"ok\":true,\"analysis\":\(CanonicalJSON.serializeHandAnalysis(analysis)),\"hints\":[\(h1),\(h2),\(h3)]}"
            }
            return "{\"ok\":true,\"analysis\":\(CanonicalJSON.serializeHandAnalysis(analysis))}"

        case "solve_all_495":
            let withHints = cmdObj["withHints"]?.boolValue == true
            let analyses = getAllClassic495Analyses()
            var items: [String] = []
            items.reserveCapacity(analyses.count)
            for a in analyses {
                if withHints {
                    let h1 = CanonicalJSON.serializeHint(try getHint(a, tier: .one))
                    let h2 = CanonicalJSON.serializeHint(try getHint(a, tier: .two))
                    let h3 = CanonicalJSON.serializeHint(try getHint(a, tier: .three))
                    items.append("{\"analysis\":\(CanonicalJSON.serializeHandAnalysis(a)),\"hints\":[\(h1),\(h2),\(h3)]}")
                } else {
                    items.append(CanonicalJSON.serializeHandAnalysis(a))
                }
            }
            return "{\"ok\":true,\"count\":\(analyses.count),\"items\":[\(items.joined(separator: ","))]}"

        case "deal_classic":
            guard let seedStr = cmdObj["seed"]?.stringValue else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            let seed = try SplitMix64.parseSeed(seedStr)
            let filter: ClassicDifficultyFilter
            if let fStr = cmdObj["difficultyFilter"]?.stringValue, fStr == "all" {
                filter = .all
            } else if let fInt = cmdObj["difficultyFilter"]?.intValue {
                filter = .dots(fInt)
            } else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            let limit = cmdObj["limit"]?.intValue
            let res = try dealClassicDeck(seed: seed, difficultyFilter: filter, limit: limit)
            return "{\"ok\":true,\"result\":\(CanonicalJSON.serializeClassicDealResult(res))}"

        case "deal_playing_cards":
            guard let deckStr = cmdObj["deckType"]?.stringValue,
                  let deckType = DeckType(rawValue: deckStr),
                  let seedStr = cmdObj["seed"]?.stringValue,
                  let guaranteed = cmdObj["guaranteedSolvable"]?.boolValue else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            let seed = try SplitMix64.parseSeed(seedStr)
            let limit = cmdObj["limit"]?.intValue
            let res = try dealPlayingCardDeck(
                deckType: deckType,
                seed: seed,
                guaranteedSolvable: guaranteed,
                limit: limit
            )
            return "{\"ok\":true,\"result\":\(CanonicalJSON.serializePlayingCardDealResult(res))}"

        case "reducer_sequence":
            guard let hand = extractIntArray(cmdObj["hand"]),
                  let actions = cmdObj["actions"]?.arrayValue else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            var state = try createReducerState(hand)
            var outcomes = ["{\"ok\":true,\"state\":\(CanonicalJSON.serializeReducerState(state))}"]
            for actVal in actions {
                guard let act = actVal.objectValue,
                      let typ = act["type"]?.stringValue else {
                    return CanonicalJSON.serializeError("INVALID_ARGUMENT")
                }
                do {
                    if typ == "step" {
                        guard let left = act["left"]?.intValue,
                              let opRaw = act["op"]?.stringValue,
                              let right = act["right"]?.intValue else {
                            return CanonicalJSON.serializeError("INVALID_ARGUMENT")
                        }
                        state = try applyStep(state, leftTileId: left, opRaw: opRaw, rightTileId: right)
                    } else if typ == "undo" {
                        state = undoStep(state)
                    } else if typ == "reset" {
                        state = resetReducerState(state)
                    } else {
                        return CanonicalJSON.serializeError("INVALID_ARGUMENT")
                    }
                    outcomes.append("{\"ok\":true,\"state\":\(CanonicalJSON.serializeReducerState(state))}")
                } catch {
                    outcomes.append(
                        "{\"ok\":false,\"error\":\(CanonicalJSON.encodeString(error.code.rawValue)),\"state\":\(CanonicalJSON.serializeReducerState(state))}"
                    )
                }
            }
            return "{\"ok\":true,\"steps\":[\(outcomes.joined(separator: ","))]}"

        case "verify_expr":
            guard let hand = extractIntArray(cmdObj["hand"]),
                  let input = cmdObj["input"]?.stringValue else {
                return CanonicalJSON.serializeError("INVALID_HAND")
            }
            let res = try verifyExpression(hand, input)
            return CanonicalJSON.serializeVerifyResult(res)

        case "splitmix_draws":
            guard let seedStr = cmdObj["seed"]?.stringValue,
                  let count = cmdObj["count"]?.intValue,
                  count >= 0 else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            let seed = try SplitMix64.parseSeed(seedStr)
            var rng = SplitMix64(seed: seed)
            var draws: [String] = []
            draws.reserveCapacity(count)
            for _ in 0..<count {
                draws.append(CanonicalJSON.encodeString(String(rng.nextU64())))
            }
            return "{\"ok\":true,\"draws\":[\(draws.joined(separator: ","))]}"

        case "splitmix_next_below":
            guard let seedStr = cmdObj["seed"]?.stringValue,
                  let bounds = cmdObj["bounds"]?.arrayValue else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            let seed = try SplitMix64.parseSeed(seedStr)
            var rng = SplitMix64(seed: seed)
            var vals: [String] = []
            vals.reserveCapacity(bounds.count)
            for bVal in bounds {
                guard let bStr = bVal.stringValue, let bound = try? SplitMix64.parseSeed(bStr) else {
                    return CanonicalJSON.serializeError("INVALID_ARGUMENT")
                }
                vals.append(CanonicalJSON.encodeString(String(try rng.nextBelow(bound))))
            }
            return "{\"ok\":true,\"values\":[\(vals.joined(separator: ","))]}"

        case "bot_decision":
            guard let seedStr = cmdObj["seed"]?.stringValue,
                  let hand = extractIntArray(cmdObj["hand"]),
                  let skillStr = cmdObj["skillLevel"]?.stringValue,
                  let skill = BotSkillLevel(rawValue: skillStr) else {
                return CanonicalJSON.serializeError("INVALID_ARGUMENT")
            }
            let seed = try SplitMix64.parseSeed(seedStr)
            let decision = try simulateBotDecision(seed: seed, hand: hand, skillLevel: skill)
            return "{\"ok\":true,\"decision\":\(CanonicalJSON.serializeBotDecision(decision))}"

        case "telemetry_summarize":
            guard let recVals = cmdObj["records"]?.arrayValue else {
                return CanonicalJSON.serializeError("INVALID_TELEMETRY_RECORD")
            }
            var rawRecords: [RawSolveRecord] = []
            rawRecords.reserveCapacity(recVals.count)
            for rv in recVals {
                guard let obj = rv.objectValue else {
                    return CanonicalJSON.serializeError("INVALID_TELEMETRY_RECORD")
                }
                rawRecords.append(
                    RawSolveRecord(
                        handKey: obj["handKey"]?.stringValue,
                        deckType: obj["deckType"]?.stringValue,
                        mathDots: obj["mathDots"]?.intValue,
                        solveMs: obj["solveMs"]?.intValue,
                        hintsUsed: obj["hintsUsed"]?.intValue,
                        solved: obj["solved"]?.boolValue
                    )
                )
            }
            let summary = try summarizeTelemetry(rawRecords)
            return "{\"ok\":true,\"summary\":\(CanonicalJSON.serializeTelemetrySummary(summary))}"

        default:
            return CanonicalJSON.serializeError("INVALID_ARGUMENT")
        }
    } catch {
        return CanonicalJSON.serializeError(error.code.rawValue)
    }
}

func runCLI() {
    let inputData: Data
    if CommandLine.arguments.count > 1 {
        let url = URL(fileURLWithPath: CommandLine.arguments[1])
        guard let data = try? Data(contentsOf: url) else {
            fputs("Failed to read input file\n", stderr)
            exit(1)
        }
        inputData = data
    } else {
        inputData = FileHandle.standardInput.readDataToEndOfFile()
    }

    guard let rawText = String(data: inputData, encoding: .utf8) else {
        fputs("Invalid UTF-8 input\n", stderr)
        exit(1)
    }

    let lines = rawText.split(whereSeparator: { $0 == "\n" || $0 == "\r" })
    var outLines: [String] = []
    for line in lines {
        let trimmed = line.trimmingCharacters(in: .whitespaces)
        if trimmed.isEmpty { continue }
        var parser = MiniJSONParser(trimmed)
        guard let parsed = parser.parse(), let obj = parsed.objectValue else {
            outLines.append(CanonicalJSON.serializeError("INVALID_ARGUMENT"))
            continue
        }
        outLines.append(executeCommand(obj))
    }

    let output = outLines.joined(separator: "\n") + "\n"
    if let data = output.data(using: .utf8) {
        FileHandle.standardOutput.write(data)
    }
}

runCLI()
