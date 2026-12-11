import Foundation

public indirect enum ExprNode: Sendable, Equatable {
    case leaf(Int)
    case binary(op: Op, left: ExprNode, right: ExprNode)

    public var precedence: Int {
        switch self {
        case .leaf:
            return 3
        case let .binary(op, _, _):
            return (op == .add || op == .sub) ? 1 : 2
        }
    }

    public var isBinary: Bool {
        if case .binary = self { return true }
        return false
    }
}

public func formatAst(_ node: ExprNode) -> String {
    switch node {
    case let .leaf(val):
        return String(val)
    case let .binary(op, left, right):
        let parentPrec = (op == .add || op == .sub) ? 1 : 2
        var leftStr = formatAst(left)
        if left.precedence < parentPrec {
            leftStr = "(\(leftStr))"
        }
        var rightStr = formatAst(right)
        if right.isBinary && right.precedence <= parentPrec {
            rightStr = "(\(rightStr))"
        }
        let opStr: String
        switch op {
        case .add: opStr = " + "
        case .sub: opStr = " - "
        case .mul: opStr = " * "
        case .div: opStr = " / "
        }
        return "\(leftStr)\(opStr)\(rightStr)"
    }
}

public func validateAndEvaluateAst(_ node: ExprNode) throws(EngineError) -> Rational {
    switch node {
    case let .leaf(val):
        return try Rational.make(Int64(val), 1)
    case let .binary(op, left, right):
        let lVal = try validateAndEvaluateAst(left)
        let rVal = try validateAndEvaluateAst(right)
        return try Rational.evalOp(lVal, op, rVal)
    }
}

private struct NormResult {
    let value: Rational
    let sign: Int // -1, 0, 1
    let key: String
}

private func collectAdditive(_ node: ExprNode, _ polarity: Int, _ out: inout [(ExprNode, Int)]) {
    if case let .binary(op, left, right) = node, op == .add || op == .sub {
        collectAdditive(left, polarity, &out)
        let rightPol = (op == .add) ? polarity : -polarity
        collectAdditive(right, rightPol, &out)
    } else {
        out.append((node, polarity))
    }
}

private func collectMultiplicative(_ node: ExprNode, _ polarity: Int, _ out: inout [(ExprNode, Int)]) {
    if case let .binary(op, left, right) = node, op == .mul || op == .div {
        collectMultiplicative(left, polarity, &out)
        let rightPol = (op == .mul) ? polarity : -polarity
        collectMultiplicative(right, rightPol, &out)
    } else {
        out.append((node, polarity))
    }
}

private func evalAlreadyValidated(_ node: ExprNode) throws(EngineError) -> Rational {
    switch node {
    case let .leaf(val):
        return try Rational.make(Int64(val), 1)
    case let .binary(op, left, right):
        let l = try evalAlreadyValidated(left)
        let r = try evalAlreadyValidated(right)
        return try Rational.evalOp(l, op, r)
    }
}

private func formatS(_ pos: [String], _ neg: [String]) -> String {
    "S([\(pos.joined(separator: ","))]|[\(neg.joined(separator: ","))])"
}

private func sortAscii(_ items: inout [String]) {
    items.sort { compareAscii($0, $1) < 0 }
}

private func normalizeNode(_ node: ExprNode) throws(EngineError) -> NormResult {
    switch node {
    case let .leaf(val):
        let r = try Rational.make(Int64(val), 1)
        let sign = r.num > 0 ? 1 : (r.num < 0 ? -1 : 0)
        return NormResult(value: r, sign: sign, key: "L(\(val))")

    case let .binary(op, _, _):
        let value = try evalAlreadyValidated(node)
        if op == .add || op == .sub {
            var boundary: [(ExprNode, Int)] = []
            collectAdditive(node, 1, &boundary)

            var posTerms: [String] = []
            var negTerms: [String] = []
            var posZero: [String] = []
            var posNZ: [String] = []
            var negNZ: [String] = []

            for (childNode, pol) in boundary {
                let child = try normalizeNode(childNode)
                if child.sign == 0 {
                    posTerms.append(child.key)
                    posZero.append(child.key)
                } else {
                    let eff = pol * child.sign
                    if eff == 1 {
                        posTerms.append(child.key)
                        posNZ.append(child.key)
                    } else {
                        negTerms.append(child.key)
                        negNZ.append(child.key)
                    }
                }
            }

            if value.num > 0 {
                sortAscii(&posTerms)
                sortAscii(&negTerms)
                return NormResult(value: value, sign: 1, key: formatS(posTerms, negTerms))
            }
            if value.num < 0 {
                sortAscii(&posTerms)
                sortAscii(&negTerms)
                return NormResult(value: value, sign: -1, key: formatS(negTerms, posTerms))
            }

            var p1 = posZero + posNZ
            var n1 = negNZ
            sortAscii(&p1)
            sortAscii(&n1)
            let k1 = formatS(p1, n1)

            var p2 = posZero + negNZ
            var n2 = posNZ
            sortAscii(&p2)
            sortAscii(&n2)
            let k2 = formatS(p2, n2)

            let key = compareAscii(k1, k2) <= 0 ? k1 : k2
            return NormResult(value: value, sign: 0, key: key)
        } else {
            var boundary: [(ExprNode, Int)] = []
            collectMultiplicative(node, 1, &boundary)

            var numFactors: [String] = []
            var denFactors: [String] = []
            var negCount = 0
            var hasZeroNumerator = false

            for (childNode, pol) in boundary {
                let child = try normalizeNode(childNode)
                if pol == 1 {
                    numFactors.append(child.key)
                    if child.sign == 0 {
                        hasZeroNumerator = true
                    }
                } else {
                    denFactors.append(child.key)
                }
                if child.sign == -1 {
                    negCount += 1
                }
            }

            sortAscii(&numFactors)
            sortAscii(&denFactors)

            let key = "P([\(numFactors.joined(separator: ","))]|[\(denFactors.joined(separator: ","))])"
            let sign = hasZeroNumerator ? 0 : (negCount % 2 == 0 ? 1 : -1)
            return NormResult(value: value, sign: sign, key: key)
        }
    }
}

public func canonicalizeAst(_ node: ExprNode) throws(EngineError) -> (value: Rational, sign: Int, canonicalKey: String) {
    let value = try validateAndEvaluateAst(node)
    let norm = try normalizeNode(node)
    let prefix = norm.sign == 1 ? "+" : (norm.sign == -1 ? "-" : "0")
    return (value: value, sign: norm.sign, canonicalKey: "\(prefix):\(norm.key)")
}

public struct SolutionSummary: Sendable, Equatable {
    public let canonicalKey: String
    public let expr: String
    public let complexityScore: Int
    public let hasFraction: Bool
    public let hasNegative: Bool
    public let usesDiv: Bool
    public let addMulOnly: Bool

    public init(
        canonicalKey: String,
        expr: String,
        complexityScore: Int,
        hasFraction: Bool,
        hasNegative: Bool,
        usesDiv: Bool,
        addMulOnly: Bool
    ) {
        self.canonicalKey = canonicalKey
        self.expr = expr
        self.complexityScore = complexityScore
        self.hasFraction = hasFraction
        self.hasNegative = hasNegative
        self.usesDiv = usesDiv
        self.addMulOnly = addMulOnly
    }
}

public struct HandAnalysis: Sendable, Equatable {
    public let hand: [Int]
    public let handKey: String
    public let solvable: Bool
    public let distinctSolutionCount: Int
    public let requiresFraction: Bool?
    public let requiresNegative: Bool?
    public let addMulOnlySolvable: Bool
    public let minComplexityScore: Int?
    public let difficultyDots: Int?
    public let preferredSolution: SolutionSummary?
    public let solutions: [SolutionSummary]
}

public func validateHand(_ hand: [Int]) throws(EngineError) -> [Int] {
    guard hand.count == 4 else {
        throw EngineError(.invalidHand)
    }
    for v in hand {
        if v < 1 || v > 24 {
            throw EngineError(.invalidHand)
        }
    }
    return hand
}

public func formatHandKey(_ hand: [Int]) -> String {
    hand.sorted().map(String.init).joined(separator: ",")
}

public func compareSolutionSummaries(_ a: SolutionSummary, _ b: SolutionSummary) -> Int {
    if a.complexityScore != b.complexityScore {
        return a.complexityScore < b.complexityScore ? -1 : 1
    }
    if a.hasFraction != b.hasFraction {
        return a.hasFraction ? 1 : -1
    }
    if a.hasNegative != b.hasNegative {
        return a.hasNegative ? 1 : -1
    }
    if a.usesDiv != b.usesDiv {
        return a.usesDiv ? 1 : -1
    }
    return compareAscii(a.expr, b.expr)
}

private final class DerivNode {
    let value: Rational
    let hasFraction: Bool
    let hasNegative: Bool
    let usesDiv: Bool
    let addMulOnly: Bool
    let complexityScore: Int
    let isBinary: Bool
    let op: Op?
    let left: DerivNode?
    let right: DerivNode?
    let leafValue: Int

    init(
        value: Rational,
        hasFraction: Bool,
        hasNegative: Bool,
        usesDiv: Bool,
        addMulOnly: Bool,
        complexityScore: Int,
        isBinary: Bool,
        op: Op?,
        left: DerivNode?,
        right: DerivNode?,
        leafValue: Int
    ) {
        self.value = value
        self.hasFraction = hasFraction
        self.hasNegative = hasNegative
        self.usesDiv = usesDiv
        self.addMulOnly = addMulOnly
        self.complexityScore = complexityScore
        self.isBinary = isBinary
        self.op = op
        self.left = left
        self.right = right
        self.leafValue = leafValue
    }

    func toExprNode() -> ExprNode {
        if !isBinary, let _ = op {
            return .leaf(leafValue)
        }
        guard isBinary, let op, let left, let right else {
            return .leaf(leafValue)
        }
        return .binary(op: op, left: left.toExprNode(), right: right.toExprNode())
    }
}

private func tryEvalDerivOp(_ left: DerivNode, _ op: Op, _ right: DerivNode) -> DerivNode? {
    let value: Rational
    do {
        switch op {
        case .add:
            value = try Rational.add(left.value, right.value)
        case .sub:
            value = try Rational.sub(left.value, right.value)
        case .mul:
            value = try Rational.mul(left.value, right.value)
        case .div:
            if right.value.num == 0 { return nil }
            value = try Rational.div(left.value, right.value)
        }
    } catch {
        return nil
    }

    let hasFraction = left.hasFraction || right.hasFraction || value.den > 1
    let hasNegative = left.hasNegative || right.hasNegative || value.num < 0
    let usesDiv = left.usesDiv || right.usesDiv || op == .div
    let addMulOnly = left.addMulOnly && right.addMulOnly && (op == .add || op == .mul)

    let stepCost: Int
    switch op {
    case .add, .mul:
        stepCost = 1
    case .sub:
        stepCost = 2 + (value.num < 0 ? 4 : 0)
    case .div:
        stepCost = 3 + (value.den > 1 ? 6 : 0)
    }
    let nestingPenalty = ((op == .sub || op == .div) && right.isBinary) ? 2 : 0
    let complexityScore = left.complexityScore + right.complexityScore + stepCost + nestingPenalty

    return DerivNode(
        value: value,
        hasFraction: hasFraction,
        hasNegative: hasNegative,
        usesDiv: usesDiv,
        addMulOnly: addMulOnly,
        complexityScore: complexityScore,
        isBinary: true,
        op: op,
        left: left,
        right: right,
        leafValue: 0
    )
}

public struct SolveInternalResult: Sendable {
    public let analysis: HandAnalysis
    public let preferredTree: ExprNode?
    public let easyMediumTree: ExprNode?
    public let easyMediumSummary: SolutionSummary?
}

public func solveHandInternal(_ rawHand: [Int]) throws(EngineError) -> SolveInternalResult {
    let hand = try validateHand(rawHand)
    let handKey = formatHandKey(hand)

    var buckets = [[DerivNode]](repeating: [], count: 16)
    for i in 0..<4 {
        let val = hand[i]
        buckets[1 << i].append(
            DerivNode(
                value: try Rational.make(Int64(val), 1),
                hasFraction: false,
                hasNegative: false,
                usesDiv: false,
                addMulOnly: true,
                complexityScore: 0,
                isBinary: false,
                op: nil,
                left: nil,
                right: nil,
                leafValue: val
            )
        )
    }

    let masksPop2 = [3, 5, 6, 9, 10, 12]
    let masksPop3 = [7, 11, 13, 14]

    for mask in masksPop2 + masksPop3 {
        var target: [DerivNode] = []
        var leftMask = (mask - 1) & mask
        while leftMask > 0 {
            let rightMask = mask ^ leftMask
            for l in buckets[leftMask] {
                for r in buckets[rightMask] {
                    for op in Op.allCases {
                        if let node = tryEvalDerivOp(l, op, r) {
                            target.append(node)
                        }
                    }
                }
            }
            leftMask = (leftMask - 1) & mask
        }
        buckets[mask] = target
    }

    var anySolution = false
    var requiresFraction = true
    var requiresNegative = true
    var addMulOnlySolvable = false
    var minComplexityScore = Int.max

    var byCanonicalKey: [String: (summary: SolutionSummary, tree: ExprNode)] = [:]
    var bestAddMul: (summary: SolutionSummary, tree: ExprNode)? = nil
    var bestNoFrac: (summary: SolutionSummary, tree: ExprNode)? = nil
    var bestOverall: (summary: SolutionSummary, tree: ExprNode)? = nil

    for leftMask in 1..<15 {
        let rightMask = 15 ^ leftMask
        for l in buckets[leftMask] {
            for r in buckets[rightMask] {
                for op in Op.allCases {
                    guard let node = tryEvalDerivOp(l, op, r), node.value == Rational.target24 else {
                        continue
                    }
                    anySolution = true
                    if !node.hasFraction { requiresFraction = false }
                    if !node.hasNegative { requiresNegative = false }
                    if node.addMulOnly { addMulOnlySolvable = true }
                    if node.complexityScore < minComplexityScore {
                        minComplexityScore = node.complexityScore
                    }

                    let tree = node.toExprNode()
                    let expr = formatAst(tree)
                    let canonicalKey = try canonicalizeAst(tree).canonicalKey
                    let summary = SolutionSummary(
                        canonicalKey: canonicalKey,
                        expr: expr,
                        complexityScore: node.complexityScore,
                        hasFraction: node.hasFraction,
                        hasNegative: node.hasNegative,
                        usesDiv: node.usesDiv,
                        addMulOnly: node.addMulOnly
                    )
                    let candidate = (summary: summary, tree: tree)

                    if let existing = byCanonicalKey[canonicalKey] {
                        if compareSolutionSummaries(summary, existing.summary) < 0 {
                            byCanonicalKey[canonicalKey] = candidate
                        }
                    } else {
                        byCanonicalKey[canonicalKey] = candidate
                    }

                    if bestOverall == nil || compareSolutionSummaries(summary, bestOverall!.summary) < 0 {
                        bestOverall = candidate
                    }
                    if summary.addMulOnly {
                        if bestAddMul == nil || compareSolutionSummaries(summary, bestAddMul!.summary) < 0 {
                            bestAddMul = candidate
                        }
                    }
                    if !summary.hasFraction {
                        if bestNoFrac == nil || compareSolutionSummaries(summary, bestNoFrac!.summary) < 0 {
                            bestNoFrac = candidate
                        }
                    }
                }
            }
        }
    }

    guard anySolution, let overall = bestOverall else {
        return SolveInternalResult(
            analysis: HandAnalysis(
                hand: hand,
                handKey: handKey,
                solvable: false,
                distinctSolutionCount: 0,
                requiresFraction: nil,
                requiresNegative: nil,
                addMulOnlySolvable: false,
                minComplexityScore: nil,
                difficultyDots: nil,
                preferredSolution: nil,
                solutions: []
            ),
            preferredTree: nil,
            easyMediumTree: nil,
            easyMediumSummary: nil
        )
    }

    let solutions = byCanonicalKey.values
        .map { $0.summary }
        .sorted { compareAscii($0.canonicalKey, $1.canonicalKey) < 0 }

    let distinctSolutionCount = solutions.count
    let difficultyDots: Int
    if requiresFraction ||
        requiresNegative ||
        (distinctSolutionCount == 1 && minComplexityScore >= 7) ||
        minComplexityScore >= 9
    {
        difficultyDots = 3
    } else if addMulOnlySolvable || (distinctSolutionCount >= 5 && minComplexityScore <= 5) {
        difficultyDots = 1
    } else {
        difficultyDots = 2
    }

    let easyMedium = bestAddMul ?? bestNoFrac ?? overall

    return SolveInternalResult(
        analysis: HandAnalysis(
            hand: hand,
            handKey: handKey,
            solvable: true,
            distinctSolutionCount: distinctSolutionCount,
            requiresFraction: requiresFraction,
            requiresNegative: requiresNegative,
            addMulOnlySolvable: addMulOnlySolvable,
            minComplexityScore: minComplexityScore,
            difficultyDots: difficultyDots,
            preferredSolution: overall.summary,
            solutions: solutions
        ),
        preferredTree: overall.tree,
        easyMediumTree: easyMedium.tree,
        easyMediumSummary: easyMedium.summary
    )
}

public func solveHand(_ hand: [Int]) throws(EngineError) -> HandAnalysis {
    try solveHandInternal(hand).analysis
}
