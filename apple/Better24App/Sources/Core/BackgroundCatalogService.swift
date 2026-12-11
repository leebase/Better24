import Better24Engine
import Foundation

public struct ClassicSlotDisplay: Sendable, Equatable {
    public let value: Int
    public let redHighlight: Bool
    public let rotationDeg: Int

    public init(value: Int, redHighlight: Bool, rotationDeg: Int) {
        self.value = value
        self.redHighlight = redHighlight
        self.rotationDeg = rotationDeg
    }

    public init(slot: ClassicSlot) {
        self.value = slot.value
        self.redHighlight = slot.redHighlight
        self.rotationDeg = slot.rotationDeg
    }
}

public struct PlayingCardDisplay: Sendable, Equatable {
    public let id: String
    public let rank: Int
    public let suit: Suit

    public init(id: String, rank: Int, suit: Suit) {
        self.id = id
        self.rank = rank
        self.suit = suit
    }

    public init(card: PlayingCard) {
        self.id = card.id
        self.rank = card.rank
        self.suit = card.suit
    }
}

public struct ActiveDealCard: Sendable, Equatable {
    public let deckType: DeckType
    public let hand: [Int]
    public let handKey: String
    public let classicSlots: [ClassicSlotDisplay]?
    public let playingCards: [PlayingCardDisplay]?
    public let analysis: HandAnalysis

    public var displayDots: Int {
        analysis.difficultyDots ?? 3
    }

    public static func makeDeterministicClassic(hand: [Int]) throws -> ActiveDealCard {
        let analysis = try solveHand(hand)
        let slots = hand.enumerated().map { idx, val in
            ClassicSlotDisplay(
                value: val,
                redHighlight: val == 6 || val == 9,
                rotationDeg: [0, 90, 180, 270][idx]
            )
        }
        return ActiveDealCard(
            deckType: .classic1to9,
            hand: hand,
            handKey: analysis.handKey,
            classicSlots: slots,
            playingCards: nil,
            analysis: analysis
        )
    }

    public static func makeDeterministicPlaying(ranks: [Int], deckType: DeckType = .playingCardsAK) throws -> ActiveDealCard {
        let analysis = try solveHand(ranks)
        let suits: [Suit] = [.spades, .hearts, .diamonds, .clubs]
        let cards = ranks.enumerated().map { idx, rank in
            PlayingCardDisplay(id: "\(rank)_\(suits[idx].rawValue)", rank: rank, suit: suits[idx])
        }
        return ActiveDealCard(
            deckType: deckType,
            hand: ranks,
            handKey: analysis.handKey,
            classicSlots: nil,
            playingCards: cards,
            analysis: analysis
        )
    }
}

public struct PreparedDeckBatch: Sendable {
    public let cards: [ActiveDealCard]
    public let exhausted: Bool
}

public enum BackgroundCatalogService {
    public static func warmCatalogOffMainActor() async {
        await Task.detached(priority: .utility) {
            _ = getAllClassic495Analyses()
        }.value
    }

    public static func dealBatch(
        deckType: DeckType,
        seed: UInt64,
        classicFilter: ClassicDifficultyFilter,
        guaranteedSolvable: Bool,
        limit: Int?
    ) async throws -> PreparedDeckBatch {
        try await Task.detached(priority: .userInitiated) {
            switch deckType {
            case .classic1to9:
                let result = try dealClassicDeck(
                    seed: seed,
                    difficultyFilter: classicFilter,
                    limit: limit
                )
                let cards = result.hands.map { item in
                    ActiveDealCard(
                        deckType: .classic1to9,
                        hand: item.hand,
                        handKey: item.handKey,
                        classicSlots: item.slots.map(ClassicSlotDisplay.init(slot:)),
                        playingCards: nil,
                        analysis: item.analysis
                    )
                }
                return PreparedDeckBatch(cards: cards, exhausted: result.exhausted)

            case .playingCardsA10, .playingCardsAK:
                let result = try dealPlayingCardDeck(
                    deckType: deckType,
                    seed: seed,
                    guaranteedSolvable: guaranteedSolvable,
                    limit: limit
                )
                let cards = result.hands.map { item in
                    ActiveDealCard(
                        deckType: deckType,
                        hand: item.hand,
                        handKey: item.handKey,
                        classicSlots: nil,
                        playingCards: item.cards.map(PlayingCardDisplay.init(card:)),
                        analysis: item.analysis
                    )
                }
                return PreparedDeckBatch(cards: cards, exhausted: result.exhausted)
            }
        }.value
    }

    public static func computeBotDecision(
        seed: UInt64,
        hand: [Int],
        skill: BotSkillLevel
    ) async throws -> BotDecision {
        try await Task.detached(priority: .userInitiated) {
            try simulateBotDecision(seed: seed, hand: hand, skillLevel: skill)
        }.value
    }

    public static func computeTelemetrySummary(entries: [PersistedTelemetryEntry]) async -> TelemetrySummary? {
        await Task.detached(priority: .utility) {
            let validRecords = entries.compactMap { $0.toEngineSolveRecord() }
            return try? summarizeTelemetry(validRecords)
        }.value
    }

    public static func computeHint(analysis: HandAnalysis, tier: HintTier) async throws -> HintResult {
        try await Task.detached(priority: .userInitiated) {
            try getHint(analysis, tier: tier)
        }.value
    }

    public static func dailySeed(for date: Date = Date(), calendar: Calendar = .current) -> UInt64 {
        let comps = calendar.dateComponents([.year, .month, .day], from: date)
        let y = comps.year ?? 2026
        let m = comps.month ?? 1
        let d = comps.day ?? 1
        let dateString = String(format: "better24-daily-%04d-%02d-%02d", y, m, d)
        var hash: UInt64 = 0xCBF2_9CE4_8422_2325
        for byte in dateString.utf8 {
            hash ^= UInt64(byte)
            hash &*= 0x0000_0100_0000_01B3
        }
        return hash
    }

    public static func dailyDateLabel(for date: Date = Date(), calendar: Calendar = .current) -> String {
        let comps = calendar.dateComponents([.year, .month, .day], from: date)
        return String(format: "%04d-%02d-%02d", comps.year ?? 2026, comps.month ?? 1, comps.day ?? 1)
    }
}
