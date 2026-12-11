import Foundation

public enum DeckType: String, Sendable, Equatable {
    case classic1to9 = "classic_1_9"
    case playingCardsA10 = "playing_cards_a10"
    case playingCardsAK = "playing_cards_ak"
}

public enum ClassicDifficultyFilter: Sendable, Equatable {
    case all
    case dots(Int)
}

public enum Suit: String, Sendable, Equatable, CaseIterable {
    case spades
    case hearts
    case diamonds
    case clubs
}

private let classicRotations = [0, 90, 180, 270]

public struct ClassicSlot: Sendable, Equatable {
    public let value: Int
    public let redHighlight: Bool
    public let rotationDeg: Int
}

public struct ClassicDealtHand: Sendable, Equatable {
    public let hand: [Int]
    public let handKey: String
    public let slots: [ClassicSlot]
    public let analysis: HandAnalysis
}

public struct PlayingCard: Sendable, Equatable {
    public let id: String
    public let rank: Int
    public let suit: Suit
}

public struct PlayingCardDealtHand: Sendable, Equatable {
    public let cards: [PlayingCard]
    public let hand: [Int]
    public let handKey: String
    public let analysis: HandAnalysis
}

public struct DeckDealResult<T: Sendable>: Sendable {
    public let hands: [T]
    public let exhausted: Bool
}

private enum ClassicCatalogCache {
    static let all495: [HandAnalysis] = {
        var results: [HandAnalysis] = []
        results.reserveCapacity(495)
        for a in 1...9 {
            for b in a...9 {
                for c in b...9 {
                    for d in c...9 {
                        // Inputs 1..9 are always valid hands
                        if let analysis = try? solveHand([a, b, c, d]) {
                            results.append(analysis)
                        }
                    }
                }
            }
        }
        return results
    }()
}

public func getAllClassic495Analyses() -> [HandAnalysis] {
    ClassicCatalogCache.all495
}

public func dealClassicDeck(
    seed: UInt64,
    difficultyFilter: ClassicDifficultyFilter = .all,
    limit: Int? = nil
) throws(EngineError) -> DeckDealResult<ClassicDealtHand> {
    if let limit, limit < 0 {
        throw EngineError(.invalidArgument, message: "limit must be non-negative")
    }
    if case let .dots(d) = difficultyFilter, d < 1 || d > 3 {
        throw EngineError(.invalidArgument, message: "Invalid classic difficultyFilter")
    }

    let catalog = getAllClassic495Analyses()
    var filtered = catalog.filter { entry in
        guard entry.solvable else { return false }
        switch difficultyFilter {
        case .all:
            return true
        case let .dots(d):
            return entry.difficultyDots == d
        }
    }

    if filtered.isEmpty {
        return DeckDealResult(hands: [], exhausted: true)
    }

    var rng = SplitMix64(seed: seed)
    try rng.shuffleInPlace(&filtered)

    let count = limit.map { min($0, filtered.count) } ?? filtered.count
    var hands: [ClassicDealtHand] = []
    hands.reserveCapacity(count)

    for i in 0..<count {
        let analysis = filtered[i]
        let h = analysis.hand
        var slots: [ClassicSlot] = []
        slots.reserveCapacity(4)
        for idx in 0..<4 {
            let v = h[idx]
            slots.append(
                ClassicSlot(
                    value: v,
                    redHighlight: (v == 6 || v == 9),
                    rotationDeg: classicRotations[idx]
                )
            )
        }
        hands.append(
            ClassicDealtHand(
                hand: h,
                handKey: analysis.handKey,
                slots: slots,
                analysis: analysis
            )
        )
    }

    return DeckDealResult(hands: hands, exhausted: count >= filtered.count)
}

public func buildOrderedPlayingCardDeck(_ deckType: DeckType) throws(EngineError) -> [PlayingCard] {
    let maxRank: Int
    switch deckType {
    case .playingCardsA10: maxRank = 10
    case .playingCardsAK: maxRank = 13
    case .classic1to9:
        throw EngineError(.invalidArgument, message: "Invalid playing card deckType")
    }
    var deck: [PlayingCard] = []
    deck.reserveCapacity(maxRank * 4)
    for rank in 1...maxRank {
        for suit in Suit.allCases {
            deck.append(PlayingCard(id: "\(rank)_\(suit.rawValue)", rank: rank, suit: suit))
        }
    }
    return deck
}

public func dealPlayingCardDeck(
    deckType: DeckType,
    seed: UInt64,
    guaranteedSolvable: Bool,
    limit: Int? = nil
) throws(EngineError) -> DeckDealResult<PlayingCardDealtHand> {
    if let limit, limit < 0 {
        throw EngineError(.invalidArgument, message: "limit must be non-negative")
    }
    var deck = try buildOrderedPlayingCardDeck(deckType)
    var rng = SplitMix64(seed: seed)
    try rng.shuffleInPlace(&deck)

    let totalBlocks = deck.count / 4
    var hands: [PlayingCardDealtHand] = []
    var block = 0

    while block < totalBlocks {
        if let limit, hands.count >= limit {
            break
        }
        let base = block * 4
        block += 1
        let cards = [deck[base], deck[base + 1], deck[base + 2], deck[base + 3]]
        let hand = cards.map(\.rank)
        let analysis = try solveHand(hand)
        if guaranteedSolvable && !analysis.solvable {
            continue
        }
        hands.append(
            PlayingCardDealtHand(
                cards: cards,
                hand: hand,
                handKey: analysis.handKey,
                analysis: analysis
            )
        )
    }

    return DeckDealResult(hands: hands, exhausted: block >= totalBlocks)
}
