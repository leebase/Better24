import Foundation

public struct SolveRecord: Sendable, Equatable {
    public let handKey: String
    public let deckType: DeckType
    public let mathDots: Int
    public let solveMs: Int
    public let hintsUsed: Int
    public let solved: Bool

    public init(
        handKey: String,
        deckType: DeckType,
        mathDots: Int,
        solveMs: Int,
        hintsUsed: Int,
        solved: Bool
    ) {
        self.handKey = handKey
        self.deckType = deckType
        self.mathDots = mathDots
        self.solveMs = solveMs
        self.hintsUsed = hintsUsed
        self.solved = solved
    }
}

public struct RawSolveRecord: Sendable {
    public let handKey: String?
    public let deckType: String?
    public let mathDots: Int?
    public let solveMs: Int?
    public let hintsUsed: Int?
    public let solved: Bool?

    public init(
        handKey: String?,
        deckType: String?,
        mathDots: Int?,
        solveMs: Int?,
        hintsUsed: Int?,
        solved: Bool?
    ) {
        self.handKey = handKey
        self.deckType = deckType
        self.mathDots = mathDots
        self.solveMs = solveMs
        self.hintsUsed = hintsUsed
        self.solved = solved
    }
}

public struct SolveRate: Sendable, Equatable {
    public let solved: Int
    public let attempts: Int
}

public enum DriftClassification: String, Sendable, Equatable {
    case insufficientData = "insufficient_data"
    case easierThanMath = "easier_than_math"
    case harderThanMath = "harder_than_math"
    case matches = "matches"
}

public struct TierSummary: Sendable, Equatable {
    public let deckType: DeckType
    public let mathDots: Int
    public let attempts: Int
    public let solvedCount: Int
    public let solveRate: SolveRate
    public let medianSolveMs: Int?
}

public struct HandSummary: Sendable, Equatable {
    public let deckType: DeckType
    public let mathDots: Int
    public let handKey: String
    public let attempts: Int
    public let solvedCount: Int
    public let solveRate: SolveRate
    public let medianSolveMs: Int?
    public let drift: DriftClassification
}

public struct TelemetrySummary: Sendable, Equatable {
    public let tiers: [TierSummary]
    public let hands: [HandSummary]
}

public func isValidHandKey(_ handKey: String) -> Bool {
    let parts = handKey.split(separator: ",", omittingEmptySubsequences: false)
    guard parts.count == 4 else { return false }
    var nums: [Int] = []
    nums.reserveCapacity(4)
    for part in parts {
        guard !part.isEmpty else { return false }
        if part.first == "0" { return false }
        for scalar in part.unicodeScalars {
            if scalar.value < 0x30 || scalar.value > 0x39 {
                return false
            }
        }
        guard let n = Int(part), n >= 1, n <= 24 else {
            return false
        }
        nums.append(n)
    }
    return nums[0] <= nums[1] && nums[1] <= nums[2] && nums[2] <= nums[3]
}

public let maxTelemetrySolveMs = 9_007_199_254_740_991

public func validateSolveRecord(_ raw: RawSolveRecord) throws(EngineError) -> SolveRecord {
    guard let handKey = raw.handKey, isValidHandKey(handKey),
          let deckStr = raw.deckType, let deckType = DeckType(rawValue: deckStr),
          let mathDots = raw.mathDots, mathDots >= 1 && mathDots <= 3,
          let solveMs = raw.solveMs, solveMs >= 1 && solveMs <= maxTelemetrySolveMs,
          let hintsUsed = raw.hintsUsed, hintsUsed >= 0 && hintsUsed <= 3,
          let solved = raw.solved else {
        throw EngineError(.invalidTelemetryRecord)
    }
    return SolveRecord(
        handKey: handKey,
        deckType: deckType,
        mathDots: mathDots,
        solveMs: solveMs,
        hintsUsed: hintsUsed,
        solved: solved
    )
}

public func validateSolveRecord(_ record: SolveRecord) throws(EngineError) -> SolveRecord {
    guard isValidHandKey(record.handKey),
          record.mathDots >= 1 && record.mathDots <= 3,
          record.solveMs >= 1 && record.solveMs <= maxTelemetrySolveMs,
          record.hintsUsed >= 0 && record.hintsUsed <= 3 else {
        throw EngineError(.invalidTelemetryRecord)
    }
    return record
}

private func computeMedianSolveMs(_ records: [SolveRecord]) -> (solvedCount: Int, medianSolveMs: Int?) {
    var solvedTimes = records.filter(\.solved).map(\.solveMs)
    let count = solvedTimes.count
    if count == 0 {
        return (0, nil)
    }
    solvedTimes.sort()
    if count % 2 == 1 {
        return (count, solvedTimes[(count - 1) / 2])
    }
    let a = S128(Int64(solvedTimes[count / 2 - 1]))
    let b = S128(Int64(solvedTimes[count / 2]))
    let (sum, _) = S128.add(a, b)
    let half = U128.divMod(sum.mag, U128(2)).q
    return (count, Int(half.lo))
}

private func classifyDrift(solvedCount: Int, medianSolveMs: Int?, baseline: Int?) -> DriftClassification {
    guard solvedCount >= 5, let m = medianSolveMs, let b = baseline else {
        return .insufficientData
    }
    let lhs5 = U128.mul64(5, UInt64(m))
    let rhs4 = U128.mul64(4, UInt64(b))
    if lhs5 <= rhs4 {
        return .easierThanMath
    }
    let lhs4 = U128.mul64(4, UInt64(m))
    let rhs5 = U128.mul64(5, UInt64(b))
    if lhs4 >= rhs5 {
        return .harderThanMath
    }
    return .matches
}

private struct TierGroupKey: Hashable {
    let deckType: DeckType
    let mathDots: Int
}

private struct HandGroupKey: Hashable {
    let deckType: DeckType
    let mathDots: Int
    let handKey: String
}

public func summarizeTelemetry(_ rawRecords: [RawSolveRecord]) throws(EngineError) -> TelemetrySummary {
    var validated: [SolveRecord] = []
    validated.reserveCapacity(rawRecords.count)
    for raw in rawRecords {
        validated.append(try validateSolveRecord(raw))
    }
    return try summarizeValidatedTelemetry(validated)
}

public func summarizeTelemetry(_ records: [SolveRecord]) throws(EngineError) -> TelemetrySummary {
    var validated: [SolveRecord] = []
    validated.reserveCapacity(records.count)
    for rec in records {
        validated.append(try validateSolveRecord(rec))
    }
    return try summarizeValidatedTelemetry(validated)
}

private func summarizeValidatedTelemetry(_ records: [SolveRecord]) throws(EngineError) -> TelemetrySummary {
    var tierGroups: [TierGroupKey: [SolveRecord]] = [:]
    var handGroups: [HandGroupKey: [SolveRecord]] = [:]

    for rec in records {
        let tKey = TierGroupKey(deckType: rec.deckType, mathDots: rec.mathDots)
        tierGroups[tKey, default: []].append(rec)

        let hKey = HandGroupKey(deckType: rec.deckType, mathDots: rec.mathDots, handKey: rec.handKey)
        handGroups[hKey, default: []].append(rec)
    }

    var tierBaseline: [TierGroupKey: Int?] = [:]
    var tiers: [TierSummary] = []
    tiers.reserveCapacity(tierGroups.count)

    for (tKey, group) in tierGroups {
        let (solvedCount, medianSolveMs) = computeMedianSolveMs(group)
        tierBaseline[tKey] = medianSolveMs
        tiers.append(
            TierSummary(
                deckType: tKey.deckType,
                mathDots: tKey.mathDots,
                attempts: group.count,
                solvedCount: solvedCount,
                solveRate: SolveRate(solved: solvedCount, attempts: group.count),
                medianSolveMs: medianSolveMs
            )
        )
    }

    tiers.sort { a, b in
        let d = compareAscii(a.deckType.rawValue, b.deckType.rawValue)
        if d != 0 { return d < 0 }
        return a.mathDots < b.mathDots
    }

    var hands: [HandSummary] = []
    hands.reserveCapacity(handGroups.count)

    for (hKey, group) in handGroups {
        let tKey = TierGroupKey(deckType: hKey.deckType, mathDots: hKey.mathDots)
        let baseline = tierBaseline[tKey] ?? nil
        let (solvedCount, medianSolveMs) = computeMedianSolveMs(group)
        hands.append(
            HandSummary(
                deckType: hKey.deckType,
                mathDots: hKey.mathDots,
                handKey: hKey.handKey,
                attempts: group.count,
                solvedCount: solvedCount,
                solveRate: SolveRate(solved: solvedCount, attempts: group.count),
                medianSolveMs: medianSolveMs,
                drift: classifyDrift(solvedCount: solvedCount, medianSolveMs: medianSolveMs, baseline: baseline)
            )
        )
    }

    hands.sort { a, b in
        let d = compareAscii(a.deckType.rawValue, b.deckType.rawValue)
        if d != 0 { return d < 0 }
        if a.mathDots != b.mathDots { return a.mathDots < b.mathDots }
        return compareAscii(a.handKey, b.handKey) < 0
    }

    return TelemetrySummary(tiers: tiers, hands: hands)
}
