import Foundation

public struct SplitMix64: Sendable {
    private var state: UInt64

    public init(seed: UInt64) {
        self.state = seed
    }

    public mutating func nextU64() -> UInt64 {
        state &+= 0x9E37_79B9_7F4A_7C15
        var z = state
        z = (z ^ (z >> 30)) &* 0xBF58_476D_1CE4_E5B9
        z = (z ^ (z >> 27)) &* 0x94D0_49BB_1331_11EB
        z = z ^ (z >> 31)
        return z
    }

    /// Unbiased uniform integer in [0, bound - 1] for bound >= 1.
    public mutating func nextBelow(_ bound: UInt64) throws(EngineError) -> UInt64 {
        guard bound >= 1 else {
            throw EngineError(.invalidArgument, message: "nextBelow bound must be >= 1")
        }
        let threshold = (0 &- bound) % bound
        while true {
            let r = nextU64()
            if r >= threshold {
                return r % bound
            }
        }
    }

    /// Descending Fisher-Yates shuffle in-place.
    public mutating func shuffleInPlace<T>(_ items: inout [T]) throws(EngineError) {
        guard items.count > 1 else { return }
        var i = items.count - 1
        while i >= 1 {
            let j = Int(try nextBelow(UInt64(i + 1)))
            if i != j {
                items.swapAt(i, j)
            }
            i -= 1
        }
    }

    public static func parseSeed(_ str: String) throws(EngineError) -> UInt64 {
        let bytes = Array(str.utf8)
        guard !bytes.isEmpty else {
            throw EngineError(.invalidArgument, message: "Seed must be canonical unsigned decimal string")
        }
        if bytes.count > 1 && bytes[0] == 0x30 {
            throw EngineError(.invalidArgument, message: "Seed must be canonical unsigned decimal string")
        }
        for b in bytes {
            guard b >= 0x30 && b <= 0x39 else {
                throw EngineError(.invalidArgument, message: "Seed must be canonical unsigned decimal string")
            }
        }
        guard let val = UInt64(str) else {
            throw EngineError(.invalidArgument, message: "Seed exceeds uint64 or is invalid")
        }
        return val
    }
}
