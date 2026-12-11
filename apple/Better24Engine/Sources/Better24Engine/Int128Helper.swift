import Foundation

/// Unsigned 128-bit integer built from UInt64 full-width operations for iOS 17+ / macOS 14+ compatibility.
public struct U128: Sendable, Equatable, Comparable, Hashable {
    public var hi: UInt64
    public var lo: UInt64

    public static let zero = U128(hi: 0, lo: 0)
    public static let one = U128(hi: 0, lo: 1)

    @inlinable
    public init(hi: UInt64, lo: UInt64) {
        self.hi = hi
        self.lo = lo
    }

    @inlinable
    public init(_ lo: UInt64) {
        self.hi = 0
        self.lo = lo
    }

    @inlinable
    public var isZero: Bool {
        hi == 0 && lo == 0
    }

    @inlinable
    public var leadingZeroBitCount: Int {
        hi != 0 ? hi.leadingZeroBitCount : 64 + lo.leadingZeroBitCount
    }

    @inlinable
    public static func < (lhs: U128, rhs: U128) -> Bool {
        lhs.hi < rhs.hi || (lhs.hi == rhs.hi && lhs.lo < rhs.lo)
    }

    @inlinable
    public static func mul64(_ a: UInt64, _ b: UInt64) -> U128 {
        let p = a.multipliedFullWidth(by: b)
        return U128(hi: p.high, lo: p.low)
    }

    @inlinable
    public static func add(_ a: U128, _ b: U128) -> (value: U128, overflow: Bool) {
        let (lo, c1) = a.lo.addingReportingOverflow(b.lo)
        let (hi1, c2) = a.hi.addingReportingOverflow(b.hi)
        let (hi2, c3) = hi1.addingReportingOverflow(c1 ? 1 : 0)
        return (U128(hi: hi2, lo: lo), c2 || c3)
    }

    @inlinable
    public static func subWrapping(_ a: U128, _ b: U128) -> U128 {
        let (lo, borrow) = a.lo.subtractingReportingOverflow(b.lo)
        let hi = a.hi &- b.hi &- (borrow ? 1 : 0)
        return U128(hi: hi, lo: lo)
    }

    @inlinable
    public func bit(_ index: Int) -> UInt64 {
        if index >= 64 {
            return (hi >> (index - 64)) & 1
        } else {
            return (lo >> index) & 1
        }
    }

    @inlinable
    public mutating func setBit(_ index: Int) {
        if index >= 64 {
            hi |= (1 << (index - 64))
        } else {
            lo |= (1 << index)
        }
    }

    @inlinable
    public static func divMod(_ a: U128, _ b: U128) -> (q: U128, r: U128) {
        precondition(!b.isZero, "Division by zero in U128")
        if b.hi == 0 {
            if a.hi == 0 {
                return (U128(hi: 0, lo: a.lo / b.lo), U128(hi: 0, lo: a.lo % b.lo))
            }
            let qHi = a.hi / b.lo
            let rHi = a.hi % b.lo
            let (qLo, rLo) = b.lo.dividingFullWidth((high: rHi, low: a.lo))
            return (U128(hi: qHi, lo: qLo), U128(hi: 0, lo: rLo))
        }
        if a < b {
            return (.zero, a)
        }
        var q = U128.zero
        var r = U128.zero
        let topBit = 127 - a.leadingZeroBitCount
        var i = topBit
        while i >= 0 {
            let carry = (r.hi >> 63) != 0
            let nextLo = (r.lo << 1) | a.bit(i)
            let nextHi = (r.hi << 1) | (r.lo >> 63)
            r = U128(hi: nextHi, lo: nextLo)
            if carry || r >= b {
                r = U128.subWrapping(r, b)
                q.setBit(i)
            }
            i -= 1
        }
        return (q, r)
    }

    @inlinable
    public static func gcd(_ a: U128, _ b: U128) -> U128 {
        var x = a
        var y = b
        while !y.isZero {
            if x.hi == 0 && y.hi == 0 {
                var a64 = x.lo
                var b64 = y.lo
                while b64 != 0 {
                    let t = a64 % b64
                    a64 = b64
                    b64 = t
                }
                return U128(hi: 0, lo: a64)
            }
            let (_, rem) = U128.divMod(x, y)
            x = y
            y = rem
        }
        return x
    }
}

/// Signed 128-bit magnitude-sign representation sufficient for exact Rational intermediates.
public struct S128: Sendable, Equatable {
    public let isNegative: Bool
    public let mag: U128

    public static let zero = S128(isNegative: false, mag: .zero)

    @inlinable
    public init(isNegative: Bool, mag: U128) {
        if mag.isZero {
            self.isNegative = false
            self.mag = .zero
        } else {
            self.isNegative = isNegative
            self.mag = mag
        }
    }

    @inlinable
    public init(_ value: Int64) {
        if value == 0 {
            self.isNegative = false
            self.mag = .zero
        } else if value < 0 {
            self.isNegative = true
            self.mag = U128(UInt64(bitPattern: 0 &- value))
        } else {
            self.isNegative = false
            self.mag = U128(UInt64(value))
        }
    }

    @inlinable
    public static func mul64(_ a: Int64, _ b: Int64) -> S128 {
        if a == 0 || b == 0 {
            return .zero
        }
        let neg = (a < 0) != (b < 0)
        let absA = a < 0 ? UInt64(bitPattern: 0 &- a) : UInt64(a)
        let absB = b < 0 ? UInt64(bitPattern: 0 &- b) : UInt64(b)
        return S128(isNegative: neg, mag: U128.mul64(absA, absB))
    }

    @inlinable
    public static func add(_ a: S128, _ b: S128) -> (value: S128, overflow: Bool) {
        if a.mag.isZero { return (b, false) }
        if b.mag.isZero { return (a, false) }
        if a.isNegative == b.isNegative {
            let (sum, ov) = U128.add(a.mag, b.mag)
            return (S128(isNegative: a.isNegative, mag: sum), ov)
        }
        if a.mag == b.mag {
            return (.zero, false)
        }
        if a.mag > b.mag {
            return (S128(isNegative: a.isNegative, mag: U128.subWrapping(a.mag, b.mag)), false)
        } else {
            return (S128(isNegative: b.isNegative, mag: U128.subWrapping(b.mag, a.mag)), false)
        }
    }

    @inlinable
    public static func sub(_ a: S128, _ b: S128) -> (value: S128, overflow: Bool) {
        let negB = S128(isNegative: !b.isNegative, mag: b.mag)
        return add(a, negB)
    }

    @inlinable
    public func negated() -> S128 {
        S128(isNegative: !isNegative, mag: mag)
    }

    @inlinable
    public func toInt64WithinMax() -> Int64? {
        guard mag.hi == 0, mag.lo <= UInt64(Int64.max) else {
            return nil
        }
        let signed = Int64(mag.lo)
        return isNegative ? -signed : signed
    }

    /// Parses canonical decimal string into S128, rejecting values >= 2^128 as overflow.
    public static func parseDecimal(_ str: String) -> S128? {
        guard !str.isEmpty else { return nil }
        var idx = str.startIndex
        var isNeg = false
        if str[idx] == "-" {
            isNeg = true
            idx = str.index(after: idx)
            guard idx < str.endIndex else { return nil }
        }
        let digits = str[idx...]
        if digits.count > 1 && digits.first == "0" {
            return nil
        }
        var acc = U128.zero
        for ch in digits {
            guard let ascii = ch.asciiValue, ascii >= 48, ascii <= 57 else {
                return nil
            }
            let d = UInt64(ascii - 48)
            // acc = acc * 10 + d
            let pLo = acc.lo.multipliedFullWidth(by: 10)
            let pHi = acc.hi.multipliedFullWidth(by: 10)
            if pHi.high != 0 { return nil }
            let (newHi1, ov1) = pHi.low.addingReportingOverflow(pLo.high)
            if ov1 { return nil }
            let (newLo, ov2) = pLo.low.addingReportingOverflow(d)
            let (newHi2, ov3) = newHi1.addingReportingOverflow(ov2 ? 1 : 0)
            if ov3 { return nil }
            acc = U128(hi: newHi2, lo: newLo)
        }
        return S128(isNegative: isNeg, mag: acc)
    }
}
