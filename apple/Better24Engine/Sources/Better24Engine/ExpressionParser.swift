import Foundation

private enum Token {
    case int(String)
    case op(Op)
    case lparen
    case rparen
}

private indirect enum ParsedAst {
    case leaf(String)
    case binary(op: Op, left: ParsedAst, right: ParsedAst)
}

private func tokenize(_ input: String) throws(EngineError) -> [Token] {
    var tokens: [Token] = []
    let scalars = Array(input.unicodeScalars)
    var i = 0
    let n = scalars.count

    while i < n {
        let sc = scalars[i]
        let v = sc.value

        if v == 0x20 {
            i += 1
            continue
        }

        if v >= 0x30 && v <= 0x39 {
            let start = i
            while i < n && scalars[i].value >= 0x30 && scalars[i].value <= 0x39 {
                i += 1
            }
            var digits = ""
            digits.unicodeScalars.append(contentsOf: scalars[start..<i])
            if digits.count > 1 && digits.first == "0" {
                throw EngineError(.syntaxError)
            }
            tokens.append(.int(digits))
            continue
        }

        if v == 0x28 { // '('
            tokens.append(.lparen)
            i += 1
        } else if v == 0x29 { // ')'
            tokens.append(.rparen)
            i += 1
        } else if v == 0x2B { // '+'
            tokens.append(.op(.add))
            i += 1
        } else if v == 0x2D || v == 0x2212 { // '-' or '−'
            tokens.append(.op(.sub))
            i += 1
        } else if v == 0x2A || v == 0x00D7 { // '*' or '×'
            tokens.append(.op(.mul))
            i += 1
        } else if v == 0x2F || v == 0x00F7 { // '/' or '÷'
            tokens.append(.op(.div))
            i += 1
        } else {
            throw EngineError(.syntaxError)
        }
    }

    return tokens
}

private func parseTokens(_ tokens: [Token]) throws(EngineError) -> (ast: ParsedAst, leafTexts: [String]) {
    var pos = 0
    var leafTexts: [String] = []

    func peek() -> Token? {
        pos < tokens.count ? tokens[pos] : nil
    }

    func parseExpr() throws(EngineError) -> ParsedAst {
        var left = try parseTerm()
        while let tok = peek(), case let .op(op) = tok, op == .add || op == .sub {
            pos += 1
            let right = try parseTerm()
            left = .binary(op: op, left: left, right: right)
        }
        return left
    }

    func parseTerm() throws(EngineError) -> ParsedAst {
        var left = try parseFactor()
        while let tok = peek(), case let .op(op) = tok, op == .mul || op == .div {
            pos += 1
            let right = try parseFactor()
            left = .binary(op: op, left: left, right: right)
        }
        return left
    }

    func parseFactor() throws(EngineError) -> ParsedAst {
        guard let tok = peek() else {
            throw EngineError(.syntaxError)
        }
        switch tok {
        case let .int(text):
            pos += 1
            leafTexts.append(text)
            return .leaf(text)
        case .lparen:
            pos += 1
            let inner = try parseExpr()
            guard let closing = peek(), case .rparen = closing else {
                throw EngineError(.syntaxError)
            }
            pos += 1
            return inner
        default:
            throw EngineError(.syntaxError)
        }
    }

    let ast = try parseExpr()
    if pos != tokens.count {
        throw EngineError(.syntaxError)
    }
    return (ast, leafTexts)
}

private func toExprNode(_ parsed: ParsedAst) throws(EngineError) -> ExprNode {
    switch parsed {
    case let .leaf(text):
        guard let val = Int(text) else {
            throw EngineError(.overflow)
        }
        return .leaf(val)
    case let .binary(op, left, right):
        return .binary(op: op, left: try toExprNode(left), right: try toExprNode(right))
    }
}

public func parseNormalizedExpr(_ input: String) throws(EngineError) -> ExprNode {
    let tokens = try tokenize(input)
    let (ast, _) = try parseTokens(tokens)
    return try toExprNode(ast)
}

public struct VerifyResult: Sendable, Equatable {
    public let value: Rational
    public let equals24: Bool
    public let canonicalKey: String
    public let normalizedExpr: String
}

public func verifyExpression(_ rawHand: [Int], _ input: String) throws(EngineError) -> VerifyResult {
    // 1. INVALID_HAND
    let hand = try validateHand(rawHand)

    // 2. INPUT_TOO_LONG (128 UTF-8 bytes)
    if input.utf8.count > 128 {
        throw EngineError(.inputTooLong)
    }

    // 3. EMPTY_INPUT (empty or ASCII spaces U+0020 only)
    var onlySpaces = true
    for b in input.utf8 {
        if b != 0x20 {
            onlySpaces = false
            break
        }
    }
    if onlySpaces {
        throw EngineError(.emptyInput)
    }

    // 4. SYNTAX_ERROR
    let tokens = try tokenize(input)
    let (ast, leafTexts) = try parseTokens(tokens)

    // 5. WRONG_NUMBERS (sorted canonical decimal strings BEFORE integer conversion)
    guard leafTexts.count == 4 else {
        throw EngineError(.wrongNumbers)
    }
    let sortedLeaves = leafTexts.sorted { compareAscii($0, $1) < 0 }
    let sortedHand = hand.map(String.init).sorted { compareAscii($0, $1) < 0 }
    if sortedLeaves != sortedHand {
        throw EngineError(.wrongNumbers)
    }

    // 6. Arithmetic evaluation (DIV_BY_ZERO, OVERFLOW) in strict left-first postorder
    let exprNode = try toExprNode(ast)
    let canonical = try canonicalizeAst(exprNode)
    let normalizedExpr = formatAst(exprNode)

    return VerifyResult(
        value: canonical.value,
        equals24: canonical.value == Rational.target24,
        canonicalKey: canonical.canonicalKey,
        normalizedExpr: normalizedExpr
    )
}
