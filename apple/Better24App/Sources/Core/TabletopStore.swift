import Better24Engine
import Foundation
import Observation
import SwiftUI

public enum TabletopSeatEdge: String, Sendable, CaseIterable, Identifiable {
    case bottom
    case left
    case top
    case right

    public var id: String { rawValue }

    public var rotationDegrees: Double {
        switch self {
        case .bottom: return 0
        case .left: return 90
        case .top: return 180
        case .right: return 270
        }
    }

    public var rotationAngle: Angle {
        .degrees(rotationDegrees)
    }

    public var buzzerKey: String {
        switch self {
        case .bottom: return "Z"
        case .left: return "Q"
        case .top: return "P"
        case .right: return "M"
        }
    }

    public var defaultPlayerName: String {
        switch self {
        case .bottom: return "South"
        case .left: return "West"
        case .top: return "North"
        case .right: return "East"
        }
    }

    public static func edges(forSeatCount count: Int) -> [TabletopSeatEdge] {
        switch count {
        case 2: return [.bottom, .top]
        case 3: return [.bottom, .left, .top]
        default: return [.bottom, .left, .top, .right]
        }
    }
}

public struct TabletopSeat: Sendable, Equatable, Identifiable {
    public let id: Int
    public let edge: TabletopSeatEdge
    public var name: String
    public var score: Int
    public var isLockedOutForCurrentCard: Bool
}

public enum TabletopDeckChoice: String, Sendable, CaseIterable, Identifiable {
    case classic1to9
    case playingCardsA10
    case playingCardsAK

    public var id: String { rawValue }

    public var displayName: String {
        switch self {
        case .classic1to9: return "Classic 1–9"
        case .playingCardsA10: return "Playing A–10"
        case .playingCardsAK: return "Playing A–K"
        }
    }

    public var engineDeckType: DeckType {
        switch self {
        case .classic1to9: return .classic1to9
        case .playingCardsA10: return .playingCardsA10
        case .playingCardsAK: return .playingCardsAK
        }
    }
}

public enum TabletopPhase: Sendable, Equatable {
    case dealing
    case openForClaims
    case claimed(seatId: Int)
    case roundSolved(winnerSeatId: Int, expr: String, pointsAwarded: Int)
    case allForfeited(solutionExpr: String?)
    case matchFinished(winnerSeatIds: [Int])
}

@Observable
@MainActor
public final class TabletopStore {
    public static let defaultShotClockDuration: Duration = .seconds(15)

    public let clock: any MonotonicClock
    public let preferencesStore: AppPreferencesStore
    private let seedGenerator: @Sendable () -> UInt64

    public var seatCount: Int
    public var targetScore: Int
    public var deckChoice: TabletopDeckChoice = .classic1to9
    public var seats: [TabletopSeat] = []
    public var phase: TabletopPhase = .dealing

    public var deckQueue: [ActiveDealCard] = []
    public var currentCardIndex: Int = 0
    public var currentCard: ActiveDealCard?

    // Active claimed player's solver state
    public var activeReducerState: ReducerState?
    public var selectedLeftTileId: Int?
    public var selectedOp: Op?
    public var activeClaimErrorText: String?

    public var shotClockRemaining: Duration = TabletopStore.defaultShotClockDuration
    public var shotClockDeadline: Duration?
    public var isPausedByScene: Bool = false

    public var hapticPulseCount: Int = 0
    public var hapticSuccessCount: Int = 0
    public var hapticErrorCount: Int = 0

    public private(set) var generationID: UInt64 = 0
    private var dealTask: Task<Void, Never>?
    private var shotClockTask: Task<Void, Never>?
    private var didBootstrap = false

    public init(
        preferencesStore: AppPreferencesStore,
        clock: any MonotonicClock = SystemMonotonicClock(),
        seedGenerator: @escaping @Sendable () -> UInt64 = { UInt64.random(in: 1...UInt64.max) }
    ) {
        self.preferencesStore = preferencesStore
        self.clock = clock
        self.seedGenerator = seedGenerator

        let prefs = preferencesStore.preferences
        self.seatCount = min(4, max(2, prefs.tabletopSeatCount))
        self.targetScore = max(1, prefs.tabletopTargetScore)
        self.seats = Self.buildSeats(
            seatCount: self.seatCount,
            customNames: prefs.tabletopPlayerNames
        )
    }

    public func bootstrapIfNeeded() {
        guard !didBootstrap else { return }
        didBootstrap = true
        startNewMatch()
    }

    public func configure(seatCount newCount: Int, targetScore newTarget: Int, deckChoice newDeck: TabletopDeckChoice? = nil) {
        let clampedCount = min(4, max(2, newCount))
        let clampedTarget = max(1, newTarget)
        seatCount = clampedCount
        targetScore = clampedTarget
        if let newDeck {
            deckChoice = newDeck
        }
        preferencesStore.updateTabletopSettings(
            seatCount: clampedCount,
            targetScore: clampedTarget,
            playerNames: preferencesStore.preferences.tabletopPlayerNames
        )
        startNewMatch()
    }

    public func renameSeat(id: Int, name: String) {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, let idx = seats.firstIndex(where: { $0.id == id }) else { return }
        seats[idx].name = trimmed
        var names = preferencesStore.preferences.tabletopPlayerNames
        if idx < names.count {
            names[idx] = trimmed
        }
        preferencesStore.updateTabletopSettings(
            seatCount: seatCount,
            targetScore: targetScore,
            playerNames: names
        )
    }

    public func startNewMatch(customSeed: UInt64? = nil) {
        let myGen = bumpGenerationAndCancelTasks()
        seats = Self.buildSeats(
            seatCount: seatCount,
            customNames: preferencesStore.preferences.tabletopPlayerNames
        )
        deckQueue = []
        currentCardIndex = 0
        currentCard = nil
        clearClaimSolverState()
        phase = .dealing

        let seed = customSeed ?? seedGenerator()
        let selectedDeckType = deckChoice.engineDeckType

        dealTask = Task { @MainActor [weak self] in
            guard let self else { return }
            do {
                let batch = try await BackgroundCatalogService.dealBatch(
                    deckType: selectedDeckType,
                    seed: seed,
                    classicFilter: .all,
                    guaranteedSolvable: true,
                    limit: 30
                )
                guard !Task.isCancelled, myGen == self.generationID else { return }
                self.deckQueue = batch.cards
                self.presentRound(index: 0, generation: myGen)
            } catch {
                guard !Task.isCancelled, myGen == self.generationID else { return }
                self.phase = .allForfeited(solutionExpr: nil)
            }
        }
    }

    /// Synchronous test-friendly loader for deterministic cards.
    public func loadDeterministicMatchForTesting(
        cards: [ActiveDealCard],
        seatCount: Int = 4,
        targetScore: Int = 10
    ) {
        let _ = bumpGenerationAndCancelTasks()
        self.seatCount = min(4, max(2, seatCount))
        self.targetScore = max(1, targetScore)
        self.seats = Self.buildSeats(
            seatCount: self.seatCount,
            customNames: preferencesStore.preferences.tabletopPlayerNames
        )
        self.deckQueue = cards
        self.presentRound(index: 0, generation: generationID)
    }

    public func rematch() {
        startNewMatch()
    }

    public func claim(seatId: Int) {
        guard case .openForClaims = phase,
              let card = currentCard,
              let seatIndex = seats.firstIndex(where: { $0.id == seatId }),
              !seats[seatIndex].isLockedOutForCurrentCard else {
            return
        }

        hapticPulseCount += 1
        activeReducerState = try? createReducerState(card.hand)
        selectedLeftTileId = nil
        selectedOp = nil
        activeClaimErrorText = nil
        phase = .claimed(seatId: seatId)
        startShotClock(generation: generationID, duration: Self.defaultShotClockDuration)
    }

    public func claimByBuzzerKey(_ key: String) {
        let upper = key.uppercased()
        guard let seat = seats.first(where: { $0.edge.buzzerKey == upper }) else { return }
        claim(seatId: seat.id)
    }

    public func tapTile(id: Int) {
        guard case let .claimed(seatId) = phase,
              let state = activeReducerState else {
            return
        }
        guard state.tiles.contains(where: { $0.id == id }) else { return }

        hapticPulseCount += 1
        if selectedLeftTileId == nil {
            selectedLeftTileId = id
            return
        }
        if selectedLeftTileId == id {
            selectedLeftTileId = nil
            selectedOp = nil
            return
        }
        if let leftId = selectedLeftTileId, let op = selectedOp {
            executeClaimStep(seatId: seatId, leftId: leftId, op: op, rightId: id)
        } else {
            selectedLeftTileId = id
        }
    }

    public func selectTileByPosition(_ positionIndex: Int) {
        guard let state = activeReducerState,
              positionIndex >= 0,
              positionIndex < state.tiles.count else {
            return
        }
        tapTile(id: state.tiles[positionIndex].id)
    }

    public func tapOperator(_ op: Op) {
        guard case .claimed = phase else { return }
        guard selectedLeftTileId != nil else {
            activeClaimErrorText = "Tap a number tile first"
            return
        }
        selectedOp = op
        activeClaimErrorText = nil
        hapticPulseCount += 1
    }

    public func undo() {
        guard case .claimed = phase, let state = activeReducerState, !state.history.isEmpty else { return }
        activeReducerState = undoStep(state)
        selectedLeftTileId = nil
        selectedOp = nil
        activeClaimErrorText = nil
        hapticPulseCount += 1
    }

    public func resetTiles() {
        guard case .claimed = phase, let state = activeReducerState else { return }
        activeReducerState = resetReducerState(state)
        selectedLeftTileId = nil
        selectedOp = nil
        activeClaimErrorText = nil
        hapticPulseCount += 1
    }

    public func clearSelection() {
        selectedLeftTileId = nil
        selectedOp = nil
    }

    public func forfeitActiveClaim() {
        guard case let .claimed(seatId) = phase else { return }
        lockOutSeatAndReopenOrReveal(seatId: seatId)
    }

    public func nextRound() {
        let nextIndex = currentCardIndex + 1
        if nextIndex < deckQueue.count {
            let myGen = bumpGenerationAndCancelTasks()
            presentRound(index: nextIndex, generation: myGen)
        } else {
            finishMatchWithTopScorers()
        }
    }

    public func handleScenePhase(_ scenePhase: ScenePhase) {
        switch scenePhase {
        case .active:
            resumeFromBackground()
        case .inactive, .background:
            pauseForBackground()
        @unknown default:
            pauseForBackground()
        }
    }

    public func pauseForBackground() {
        guard !isPausedByScene else { return }
        isPausedByScene = true
        if case .claimed = phase, let deadline = shotClockDeadline {
            shotClockRemaining = max(.zero, deadline - clock.now)
            shotClockDeadline = nil
            shotClockTask?.cancel()
            shotClockTask = nil
        }
    }

    public func resumeFromBackground() {
        guard isPausedByScene else { return }
        isPausedByScene = false
        if case let .claimed(seatId) = phase {
            if shotClockRemaining <= .zero {
                lockOutSeatAndReopenOrReveal(seatId: seatId)
            } else {
                startShotClock(generation: generationID, duration: shotClockRemaining)
            }
        }
    }

    /// Exposed for unit testing exact deadline ties (`now == deadline`).
    public func evaluateShotClockDeadlineNow() {
        guard case let .claimed(seatId) = phase, let deadline = shotClockDeadline else { return }
        let rem = deadline - clock.now
        shotClockRemaining = max(.zero, rem)
        if clock.now >= deadline {
            lockOutSeatAndReopenOrReveal(seatId: seatId)
        }
    }

    public var activeClaimedSeat: TabletopSeat? {
        guard case let .claimed(seatId) = phase else { return nil }
        return seats.first(where: { $0.id == seatId })
    }

    // MARK: - Private

    private static func buildSeats(seatCount: Int, customNames: [String]) -> [TabletopSeat] {
        let edges = TabletopSeatEdge.edges(forSeatCount: seatCount)
        return edges.enumerated().map { idx, edge in
            let custom = idx < customNames.count ? customNames[idx].trimmingCharacters(in: .whitespacesAndNewlines) : ""
            return TabletopSeat(
                id: idx,
                edge: edge,
                name: custom.isEmpty ? edge.defaultPlayerName : custom,
                score: 0,
                isLockedOutForCurrentCard: false
            )
        }
    }

    private func presentRound(index: Int, generation: UInt64) {
        guard generation == generationID, index < deckQueue.count else { return }
        currentCardIndex = index
        currentCard = deckQueue[index]
        for idx in seats.indices {
            seats[idx].isLockedOutForCurrentCard = false
        }
        clearClaimSolverState()
        phase = .openForClaims
    }

    private func executeClaimStep(seatId: Int, leftId: Int, op: Op, rightId: Int) {
        guard let state = activeReducerState else { return }
        do {
            let next = try applyStep(state, leftTileId: leftId, op: op, rightTileId: rightId)
            activeReducerState = next
            selectedLeftTileId = nil
            selectedOp = nil
            activeClaimErrorText = nil

            switch next.status {
            case .inProgress:
                break
            case .solved:
                let expr = next.tiles.first?.expr ?? "24"
                completeRoundWin(seatId: seatId, expr: expr)
            case .deadEnd:
                hapticErrorCount += 1
                let val = next.tiles.first?.value.displayString ?? "?"
                activeClaimErrorText = "Reached \(val) (not 24) — Undo or Forfeit"
            }
        } catch let err {
            hapticErrorCount += 1
            selectedLeftTileId = nil
            selectedOp = nil
            activeClaimErrorText = err.code == .divByZero ? "Cannot divide by zero" : "Invalid move"
        }
    }

    private func completeRoundWin(seatId: Int, expr: String) {
        guard let card = currentCard,
              let idx = seats.firstIndex(where: { $0.id == seatId }) else {
            return
        }
        stopShotClock()
        let points = max(1, card.displayDots)
        seats[idx].score += points
        hapticSuccessCount += 1

        preferencesStore.recordOutcome(
            mode: "tabletop_\(seatCount)p",
            deckType: card.deckType,
            handKey: card.handKey,
            mathDots: card.analysis.difficultyDots,
            solved: true,
            solveMs: elapsedShotClockMs(),
            hintsUsed: 0,
            expression: expr,
            winnerLabel: seats[idx].name
        )

        clearClaimSolverState()

        if seats[idx].score >= targetScore {
            finishMatchWithTopScorers()
        } else {
            phase = .roundSolved(winnerSeatId: seatId, expr: expr, pointsAwarded: points)
        }
    }

    private func lockOutSeatAndReopenOrReveal(seatId: Int) {
        stopShotClock()
        hapticErrorCount += 1
        if let idx = seats.firstIndex(where: { $0.id == seatId }) {
            seats[idx].isLockedOutForCurrentCard = true
        }
        clearClaimSolverState()

        let anyRemaining = seats.contains(where: { !$0.isLockedOutForCurrentCard })
        if anyRemaining {
            phase = .openForClaims
        } else {
            if let card = currentCard {
                preferencesStore.recordOutcome(
                    mode: "tabletop_\(seatCount)p",
                    deckType: card.deckType,
                    handKey: card.handKey,
                    mathDots: card.analysis.difficultyDots,
                    solved: false,
                    solveMs: 15_000,
                    hintsUsed: 0,
                    expression: card.analysis.preferredSolution?.expr
                )
            }
            phase = .allForfeited(solutionExpr: currentCard?.analysis.preferredSolution?.expr)
        }
    }

    private func finishMatchWithTopScorers() {
        stopShotClock()
        clearClaimSolverState()
        let maxScore = seats.map(\.score).max() ?? 0
        let winners = seats.filter { $0.score == maxScore }.map(\.id)
        phase = .matchFinished(winnerSeatIds: winners)
    }

    private func startShotClock(generation: UInt64, duration: Duration) {
        shotClockTask?.cancel()
        shotClockRemaining = duration
        let deadline = clock.now + duration
        shotClockDeadline = deadline

        if clock.now >= deadline {
            if case let .claimed(seatId) = phase {
                lockOutSeatAndReopenOrReveal(seatId: seatId)
            }
            return
        }

        shotClockTask = Task { @MainActor [weak self] in
            guard let self else { return }
            while !Task.isCancelled, generation == self.generationID {
                guard case let .claimed(seatId) = self.phase,
                      let currentDeadline = self.shotClockDeadline else {
                    return
                }
                let rem = currentDeadline - self.clock.now
                if rem <= .zero {
                    self.shotClockRemaining = .zero
                    self.lockOutSeatAndReopenOrReveal(seatId: seatId)
                    return
                }
                self.shotClockRemaining = rem
                let step = min(rem, .milliseconds(200))
                do {
                    try await self.clock.sleep(for: step)
                } catch {
                    return
                }
            }
        }
    }

    private func stopShotClock() {
        shotClockTask?.cancel()
        shotClockTask = nil
        shotClockDeadline = nil
    }

    private func clearClaimSolverState() {
        activeReducerState = nil
        selectedLeftTileId = nil
        selectedOp = nil
        activeClaimErrorText = nil
        shotClockRemaining = Self.defaultShotClockDuration
        shotClockDeadline = nil
    }

    private func elapsedShotClockMs() -> Int {
        let elapsed = max(.milliseconds(1), Self.defaultShotClockDuration - shotClockRemaining)
        let comps = elapsed.components
        return max(1, Int(comps.seconds * 1000 + comps.attoseconds / 1_000_000_000_000_000))
    }

    @discardableResult
    private func bumpGenerationAndCancelTasks() -> UInt64 {
        generationID &+= 1
        dealTask?.cancel()
        dealTask = nil
        shotClockTask?.cancel()
        shotClockTask = nil
        return generationID
    }
}
