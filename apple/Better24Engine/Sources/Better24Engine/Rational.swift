import Foundation

public enum EngineErrorCode: String, Sendable, Equatable {
    case divByZero = "DIV_BY_ZERO"
    case overflow = "OVERFLOW"
    case invalidHand = "INVALID_HAND"
    case invalidOp = "INVALID_OP"
    case terminalState = "TERMINAL_STATE"
    case sameTile = "SAME_TILE"
    case unknownTile = "UNKNOWN_TILE"
    case inputTooLong = "INPUT_TOO_LONG"
    case emptyInput = "EMPTY_INPUT"
    case syntaxError = "SYNTAX_ERROR"
    case wrongNumbers = "WRONG_NUMBERS"
    case invalidTelemetryRecord = "INVALID_TELEMETRY_RECORD"
    case invalidArgument = "INVALID_ARGUMENT"
}

public struct EngineError: Error, Sendable, Equatable {
    public let code: EngineErrorCode
    public let message: String

    public init(_ code: EngineErrorCode, message: String? = nil) {
        self.code = code
        self.message = message ?? code.rawValue
    }
}

public enum Op: String, Sendable, Equatable, CaseIterable {
    case add
    case sub
    case mul
    case div
}

/// Unsigned UTF-8 / ASCII byte comparison.
@inlinable
public func compareAscii(_ a: String, _ b: String) -> Int {
    let aBytes = Array(a.utf8)
    let bBytes = Array(b.utf8)
    if aBytes == bBytes { return 0 }
    return aBytes.lexicographicallyPrecedes(bBytes) ? -1 : 1
}

public struct Rational: Sendable, Equatable, Hashable {
    public let num: Int64
    public let den: Int64

    public static let zero = Rational(uncheckedNum: 0, den: 1)
    public static let target24 = Rational(uncheckedNum: 24, den: 1)

    @usableFromInline
    init(uncheckedNum: Int64, den: Int64) {
        self.num = uncheckedNum
        self.den = den
    }

    public static func make(_ num: Int64, _ den: Int64 = 1) throws(EngineError) -> Rational {
        try make128(S128(num), S128(den))
    }

    public static func make128(_ num: S128, _ den: S128) throws(EngineError) -> Rational {
        if den.mag.isZero {
            throw EngineError(.divByZero)
        }
        if num.mag.isZero {
            return .zero
        }
        let resultNeg = num.isNegative != den.isNegative
        let absN = num.mag
        let absD = den.mag
        let g = U128.gcd(absN, absD)
        let redN: U128
        let redD: U128
        if g == U128.one {
            redN = absN
            redD = absD
        } else {
            redN = U128.divMod(absN, g).q
            redD = U128.divMod(absD, g).q
        }
        guard redN.hi == 0, redN.lo <= UInt64(Int64.max),
              redD.hi == 0, redD.lo >= 1, redD.lo <= UInt64(Int64.max) else {
            throw EngineError(.overflow)
        }
        let finalNum = resultNeg ? -Int64(redN.lo) : Int64(redN.lo)
        let finalDen = Int64(redD.lo)
        return Rational(uncheckedNum: finalNum, den: finalDen)
    }

    private static func isValidDecimalFormat(_ s: String) -> Bool {
        guard !s.isEmpty else { return false }
        var idx = s.startIndex
        if s[idx] == "-" {
            idx = s.index(after: idx)
            guard idx < s.endIndex else { return false }
        }
        let digits = s[idx...]
        if digits.count > 1 && digits.first == "0" {
            return false
        }
        for ch in digits {
            guard let ascii = ch.asciiValue, ascii >= 48, ascii <= 57 else {
                return false
            }
        }
        return true
    }

    public static func parseStrings(_ numStr: String, _ denStr: String) throws(EngineError) -> Rational {
        guard isValidDecimalFormat(numStr), isValidDecimalFormat(denStr) else {
            throw EngineError(.invalidArgument, message: "Invalid rational decimal string")
        }
        if denStr == "0" || denStr == "-0" {
            throw EngineError(.divByZero)
        }
        guard let n128 = S128.parseDecimal(numStr),
              let d128 = S128.parseDecimal(denStr),
              n128.toInt64WithinMax() != nil,
              d128.toInt64WithinMax() != nil else {
            throw EngineError(.overflow)
        }
        return try make128(n128, d128)
    }

    @inlinable
    public var displayString: String {
        den == 1 ? String(num) : "\(num)/\(den)"
    }

    public static func add(_ a: Rational, _ b: Rational) throws(EngineError) -> Rational {
        let p1 = S128.mul64(a.num, b.den)
        let p2 = S128.mul64(b.num, a.den)
        let (numSum, ov) = S128.add(p1, p2)
        if ov { throw EngineError(.overflow) }
        let denProd = S128(isNegative: false, mag: U128.mul64(UInt64(a.den), UInt64(b.den)))
        return try make128(numSum, denProd)
    }

    public static func sub(_ a: Rational, _ b: Rational) throws(EngineError) -> Rational {
        let p1 = S128.mul64(a.num, b.den)
        let p2 = S128.mul64(b.num, a.den)
        let (numDiff, ov) = S128.sub(p1, p2)
        if ov { throw EngineError(.overflow) }
        let denProd = S128(isNegative: false, mag: U128.mul64(UInt64(a.den), UInt64(b.den)))
        return try make128(numDiff, denProd)
    }

    public static func mul(_ a: Rational, _ b: Rational) throws(EngineError) -> Rational {
        let numProd = S128.mul64(a.num, b.num)
        let denProd = S128(isNegative: false, mag: U128.mul64(UInt64(a.den), UInt64(b.den)))
        return try make128(numProd, denProd)
    }

    public static func div(_ a: Rational, _ b: Rational) throws(EngineError) -> Rational {
        if b.num == 0 {
            throw EngineError(.divByZero)
        }
        let numProd = S128.mul64(a.num, b.den)
        let denProd = S128.mul64(a.den, b.num)
        return try make128(numProd, denProd)
    }

    public static func evalOp(_ a: Rational, _ op: Op, _ b: Rational) throws(EngineError) -> Rational {
        switch op {
        case .add: return try add(a, b)
        case .sub: return try sub(a, b)
        case .mul: return try mul(a, b)
        case .div: return try div(a, b)
        }
    }
}
