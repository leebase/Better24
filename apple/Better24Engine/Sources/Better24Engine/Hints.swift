import Foundation

public enum HintTier: Int, Sendable, Equatable {
    case one = 1
    case two = 2
    case three = 3
}

public enum HintResult: Sendable, Equatable {
    case unsolvable(tier: Int)
    case lastStepOp(op: Op, message: String)
    case firstStep(left: Rational, op: Op, right: Rational, result: Rational, message: String)
    case fullSolution(expr: String, distinctSolutionCount: Int, message: String)
}

private func opLabel(_ op: Op) -> String {
    switch op {
    case .add: return "addition (+)"
    case .sub: return "subtraction (\u{2212})"
    case .mul: return "multiplication (\u{00d7})"
    case .div: return "division (\u{00f7})"
    }
}

private func opGlyph(_ op: Op) -> String {
    switch op {
    case .add: return "+"
    case .sub: return "\u{2212}"
    case .mul: return "\u{00d7}"
    case .div: return "\u{00f7}"
    }
}

private func findFirstPostorderBinaryNode(_ node: ExprNode) -> (op: Op, left: ExprNode, right: ExprNode)? {
    guard case let .binary(op, left, right) = node else {
        return nil
    }
    if let foundLeft = findFirstPostorderBinaryNode(left) {
        return foundLeft
    }
    if let foundRight = findFirstPostorderBinaryNode(right) {
        return foundRight
    }
    return (op, left, right)
}

public func getHint(_ handAnalysis: HandAnalysis, tier rawTier: Int) throws(EngineError) -> HintResult {
    guard let tier = HintTier(rawValue: rawTier) else {
        throw EngineError(.invalidArgument, message: "Hint tier must be 1, 2, or 3")
    }
    return try getHint(handAnalysis, tier: tier)
}

public func getHint(_ handAnalysis: HandAnalysis, tier: HintTier) throws(EngineError) -> HintResult {
    guard handAnalysis.solvable, let preferred = handAnalysis.preferredSolution else {
        return .unsolvable(tier: tier.rawValue)
    }

    let tree = try parseNormalizedExpr(preferred.expr)
    guard case let .binary(rootOp, _, _) = tree else {
        throw EngineError(.invalidArgument, message: "Preferred solution must be a binary expression")
    }

    switch tier {
    case .one:
        return .lastStepOp(op: rootOp, message: "Final step uses \(opLabel(rootOp))")

    case .two:
        guard let first = findFirstPostorderBinaryNode(tree),
              case let .leaf(lNum) = first.left,
              case let .leaf(rNum) = first.right else {
            throw EngineError(.invalidArgument, message: "First postorder binary node must have leaf operands")
        }
        let leftVal = try Rational.make(Int64(lNum), 1)
        let rightVal = try Rational.make(Int64(rNum), 1)
        let result = try Rational.evalOp(leftVal, first.op, rightVal)
        let msg = "Try combining \(leftVal.displayString) \(opGlyph(first.op)) \(rightVal.displayString) = \(result.displayString)"
        return .firstStep(left: leftVal, op: first.op, right: rightVal, result: result, message: msg)

    case .three:
        let count = handAnalysis.distinctSolutionCount
        let noun = count == 1 ? "solution" : "solutions"
        let msg = "\(preferred.expr) = 24 (\(count) distinct \(noun))"
        return .fullSolution(expr: preferred.expr, distinctSolutionCount: count, message: msg)
    }
}
