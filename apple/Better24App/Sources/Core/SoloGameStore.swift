import Better24Engine
import Foundation
import Observation
import SwiftUI

public enum SoloGameMode: String, Sendable, CaseIterable, Identifiable {
    case classic1to9
    case playingCardsA10
    case playingCardsAK
    case blitz3Min
    case daily10
    case vsBot

    public var id: String { rawValue }

    public var shortTitle: String {
        switch self {
        case .classic1to9: return "Classic"
        case .playingCardsA10: return "A–10"
        case .playingCardsAK: return "A–K"
        case .blitz3Min: return "Blitz 3m"
        case .daily10: return "Daily 10"
        case .vsBot: return "vs Bot"
        }
    }

    public var fullTitle: String {
        switch self {
        case .classic1to9: return "Classic 1–9"
        case .playingCardsA10: return "Playing Cards A–10"
        case .playingCardsAK: return "Playing Cards A–K"
        case .blitz3Min: return "Timed Blitz (3:00)"
        case .daily10: return "Daily 10-Card Seed"
        case .vsBot: return "vs Non-LLM Bot"
        }
    }

    public var deckType: DeckType {
        switch self {
        case .classic1to9, .blitz3Min, .daily10, .vsBot:
            return .classic1to9
        case .playingCardsA10:
            return .playingCardsA10
        case .playingCardsAK:
            return .playingCardsAK
        }
    }

    public var persistedMode: PersistedGameMode {
        switch self {
        case .classic1to9: return .classic1to9
        case .playingCardsA10: return .playingCardsA10
        case .playingCardsAK: return .playingCardsAK
        case .blitz3Min: return .blitz3Min
        case .daily10: return .daily10
        case .vsBot: return .vsBot
        }
    }

    public init(persisted: PersistedGameMode) {
        switch persisted {
        case .classic1to9, .tabletop: self = .classic1to9
        case .playingCardsA10: self = .playingCardsA10
        case .playingCardsAK: self = .playingCardsAK
        case .blitz3Min: self = .blitz3Min
        case .daily10: self = .daily10
        case .vsBot: self = .vsBot
        }
    }
}

public enum BotTurnState: Sendable, Equatable {
    case idle
    case thinking
    case claiming
    case solvedCard(expr: String)
    case passed
}

public struct GameStatusBanner: Sendable, Equatable {
    public enum Kind: Sendable, Equatable {
        case info
        case success
        case warning
        case error
    }

    public let kind: Kind
    public let text: String
}

@Observable
@MainActor
public final class SoloGameStore {
    public let clock: any MonotonicClock
    public let preferencesStore: AppPreferencesStore
    private let seedGenerator: @Sendable () -> UInt64

    public var mode: SoloGameMode
    public var classicFilter: ClassicDifficultyFilter
    public var guaranteedSolvablePlayingCards: Bool
    public var botSkill: BotSkillLevel

    public var deckQueue: [ActiveDealCard] = []
    public var currentCardIndex: Int = 0
    public var currentCard: ActiveDealCard?
    public var reducerState: ReducerState?
    public var selectedLeftTileId: Int?
    public var selectedOp: Op?

    public var statusBanner: GameStatusBanner?
    public var revealedHintTier: Int = 0
    public var hintMessages: [String] = []
    public var isDealing: Bool = false
    public var isCardCompleted: Bool = false
    public var isPausedByScene: Bool = false

    // Session scores
    public var sessionSolvedCount: Int = 0
    public var sessionAttemptCount: Int = 0

    // Blitz 3-min state
    public static let blitzTotalDuration: Duration = .seconds(180)
    public static let autoAdvanceDuration: Duration = .milliseconds(1500)
    public var blitzRemaining: Duration = SoloGameStore.blitzTotalDuration
    public var blitzDeadline: Duration?
    public var blitzScore: Int = 0
    public var blitzEnded: Bool = false

    // Daily 10 state
    public var dailyDateLabel: String = BackgroundCatalogService.dailyDateLabel()
    public var dailyCompleted: Bool = false

    // Bot state
    public var playerVsBotScore: Int = 0
    public var botScore: Int = 0
    public var botState: BotTurnState = .idle
    public var botDecision: BotDecision?
    public var botClaimDeadline: Duration?
    public var botSolveDeadline: Duration?
    public var botRemainingClaim: Duration?
    public var botRemainingSolve: Duration?

    // Haptics event counter (observed by iOS view)
    public var hapticPulseCount: Int = 0
    public var hapticSuccessCount: Int = 0
    public var hapticErrorCount: Int = 0

    // Monotonic generation token for strict stale-task cancellation (P2-A2)
    public private(set) var generationID: UInt64 = 0
    private var blitzSessionID: UInt64 = 0

    private var dealTask: Task<Void, Never>?
    private var blitzTask: Task<Void, Never>?
    private var botTask: Task<Void, Never>?
    private var botTaskToken: UUID?
    private var advanceTask: Task<Void, Never>?
    private var advanceTaskToken: UUID?
    private var advanceDeadline: Duration?
    private var advanceRemaining: Duration?
    private var hintTask: Task<Void, Never>?
    private var hintTaskToken: UUID?
    private var requestedHintTargetTier: Int = 0

    private var handActiveAccumulated: Duration = .zero
    private var handActiveStartedAt: Duration?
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
        self.mode = SoloGameMode(persisted: prefs.lastGameMode)
        if let dots = prefs.classicDifficultyFilter, (1...3).contains(dots) {
            self.classicFilter = .dots(dots)
        } else {
            self.classicFilter = .all
        }
        self.guaranteedSolvablePlayingCards = prefs.guaranteedSolvablePlayingCards
        self.botSkill = prefs.botSkill.engineSkill
    }

    public func bootstrapIfNeeded() {
        guard !didBootstrap else { return }
        didBootstrap = true
        Task { @MainActor in
            await BackgroundCatalogService.warmCatalogOffMainActor()
        }
        startNewSession()
    }

    public func switchMode(_ newMode: SoloGameMode) {
        mode = newMode
        preferencesStore.updateLastMode(newMode.persistedMode)
        startNewSession()
    }

    public func setClassicFilter(_ filter: ClassicDifficultyFilter) {
        classicFilter = filter
        switch filter {
        case .all:
            preferencesStore.updateClassicFilter(nil)
        case let .dots(d):
            preferencesStore.updateClassicFilter(d)
        }
        if mode == .classic1to9 {
            startNewSession()
        }
    }

    public func setGuaranteedSolvable(_ guaranteed: Bool) {
        guaranteedSolvablePlayingCards = guaranteed
        preferencesStore.updateGuaranteedSolvable(guaranteed)
        if mode == .playingCardsA10 || mode == .playingCardsAK {
            startNewSession()
        }
    }

    public func setBotSkill(_ skill: BotSkillLevel) {
        botSkill = skill
        if let persisted = PersistedBotSkill(rawValue: skill.rawValue) {
            preferencesStore.updateBotSkill(persisted)
        }
        if mode == .vsBot {
            startNewSession()
        }
    }

    public func startNewSession(customSeed: UInt64? = nil) {
        let myGen = bumpGenerationAndCancelAllTasks()

        deckQueue = []
        currentCardIndex = 0
        currentCard = nil
        reducerState = nil
        selectedLeftTileId = nil
        selectedOp = nil
        statusBanner = nil
        revealedHintTier = 0
        requestedHintTargetTier = 0
        hintMessages = []
        isCardCompleted = false
        sessionSolvedCount = 0
        sessionAttemptCount = 0
        dailyCompleted = false
        dailyDateLabel = BackgroundCatalogService.dailyDateLabel()

        blitzEnded = false
        blitzScore = 0
        blitzRemaining = Self.blitzTotalDuration
        blitzDeadline = nil

        playerVsBotScore = 0
        botScore = 0
        resetBotTurnState()

        isDealing = true

        let targetMode = mode
        let targetFilter = classicFilter
        let guaranteed = guaranteedSolvablePlayingCards
        let seed: UInt64
        let limit: Int?

        switch targetMode {
        case .daily10:
            seed = customSeed ?? BackgroundCatalogService.dailySeed()
            limit = 10
        case .classic1to9, .blitz3Min, .vsBot:
            seed = customSeed ?? seedGenerator()
            limit = 40
        case .playingCardsA10, .playingCardsAK:
            seed = customSeed ?? seedGenerator()
            limit = nil
        }

        dealTask = Task { @MainActor [weak self] in
            guard let self else { return }
            do {
                let batch = try await BackgroundCatalogService.dealBatch(
                    deckType: targetMode.deckType,
                    seed: seed,
                    classicFilter: targetMode == .classic1to9 ? targetFilter : .all,
                    guaranteedSolvable: targetMode == .playingCardsA10 || targetMode == .playingCardsAK ? guaranteed : true,
                    limit: limit
                )
                guard !Task.isCancelled, myGen == self.generationID else { return }
                self.deckQueue = batch.cards
                self.isDealing = false
                if targetMode == .blitz3Min {
                    self.startBlitzClock(preservingRemaining: false)
                }
                self.presentCard(at: 0, generation: myGen)
            } catch {
                guard !Task.isCancelled, myGen == self.generationID else { return }
                self.isDealing = false
                self.statusBanner = GameStatusBanner(kind: .error, text: "Failed to deal deck.")
            }
        }
    }

    /// Synchronous test-friendly loader for deterministic cards without waiting on async batch deal.
    public func loadDeterministicCardsForTesting(_ cards: [ActiveDealCard], startBlitz: Bool = false) {
        let myGen = bumpGenerationAndCancelAllTasks()
        deckQueue = cards
        currentCardIndex = 0
        isDealing = false
        blitzEnded = false
        blitzScore = 0
        blitzRemaining = Self.blitzTotalDuration
        blitzDeadline = nil
        playerVsBotScore = 0
        botScore = 0
        resetBotTurnState()
        if startBlitz {
            startBlitzClock(preservingRemaining: false)
        }
        presentCard(at: 0, generation: myGen)
    }

    public func nextHand() {
        guard !isDealing else { return }
        if mode == .blitz3Min {
            if blitzEnded { return }
            if let deadline = blitzDeadline {
                let rem = deadline - clock.now
                blitzRemaining = max(.zero, rem)
                if rem <= .zero {
                    finishBlitz()
                    return
                }
            }
        }
        let nextIndex = currentCardIndex + 1
        if nextIndex < deckQueue.count {
            let myGen = bumpGenerationAndCancelHandTasks()
            presentCard(at: nextIndex, generation: myGen)
        } else if mode == .daily10 {
            let _ = bumpGenerationAndCancelAllTasks()
            dailyCompleted = true
            currentCard = nil
            reducerState = nil
            statusBanner = GameStatusBanner(
                kind: .success,
                text: "Daily 10 complete! Solved \(sessionSolvedCount)/\(deckQueue.count)."
            )
        } else {
            // Re-deal another batch for continuous play without resetting session counts or Blitz deadline
            dealContinuationBatch()
        }
    }

    private func dealContinuationBatch() {
        let myGen = bumpGenerationAndCancelHandTasks()
        let targetMode = mode
        let targetFilter = classicFilter
        let guaranteed = guaranteedSolvablePlayingCards
        let seed = seedGenerator()
        let limit: Int? = (targetMode == .playingCardsA10 || targetMode == .playingCardsAK) ? nil : 40
        isDealing = true

        dealTask = Task { @MainActor [weak self] in
            guard let self else { return }
            do {
                let batch = try await BackgroundCatalogService.dealBatch(
                    deckType: targetMode.deckType,
                    seed: seed,
                    classicFilter: targetMode == .classic1to9 ? targetFilter : .all,
                    guaranteedSolvable: (targetMode == .playingCardsA10 || targetMode == .playingCardsAK) ? guaranteed : true,
                    limit: limit
                )
                guard !Task.isCancelled, myGen == self.generationID else { return }
                if targetMode == .blitz3Min && self.blitzEnded {
                    self.isDealing = false
                    return
                }
                self.deckQueue = batch.cards
                self.isDealing = false
                self.presentCard(at: 0, generation: myGen)
            } catch {
                guard !Task.isCancelled, myGen == self.generationID else { return }
                self.isDealing = false
            }
        }
    }

    public func skipHand() {
        guard let card = currentCard, !isCardCompleted else { return }
        if mode == .blitz3Min {
            if blitzEnded { return }
            recordCurrentHandAttempt(solved: false, expr: nil)
        } else {
            recordCurrentHandAttempt(solved: false, expr: nil)
        }
        statusBanner = GameStatusBanner(
            kind: .info,
            text: card.analysis.preferredSolution.map { "Skipped. Example: \($0.expr) = 24" } ?? "Skipped unsolvable hand."
        )
        nextHand()
    }

    public func tapTile(id: Int) {
        guard let state = reducerState, !isCardCompleted else { return }
        if mode == .blitz3Min && blitzEnded { return }
        if mode == .vsBot, case .solvedCard = botState { return }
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
            executeMerge(leftId: leftId, op: op, rightId: id)
        } else {
            selectedLeftTileId = id
        }
    }

    public func selectTileByPosition(_ positionIndex: Int) {
        guard let state = reducerState,
              positionIndex >= 0,
              positionIndex < state.tiles.count else {
            return
        }
        tapTile(id: state.tiles[positionIndex].id)
    }

    public func tapOperator(_ op: Op) {
        guard reducerState != nil, !isCardCompleted else { return }
        if mode == .blitz3Min && blitzEnded { return }
        if mode == .vsBot, case .solvedCard = botState { return }
        if selectedLeftTileId == nil {
            statusBanner = GameStatusBanner(kind: .info, text: "Select a number tile first.")
            return
        }
        selectedOp = op
        hapticPulseCount += 1
    }

    public func clearSelection() {
        selectedLeftTileId = nil
        selectedOp = nil
    }

    public func undo() {
        guard let state = reducerState, !state.history.isEmpty, !isCardCompleted else { return }
        reducerState = undoStep(state)
        selectedLeftTileId = nil
        selectedOp = nil
        statusBanner = nil
        hapticPulseCount += 1
    }

    public func resetTiles() {
        guard let state = reducerState, !isCardCompleted else { return }
        reducerState = resetReducerState(state)
        selectedLeftTileId = nil
        selectedOp = nil
        statusBanner = nil
        hapticPulseCount += 1
    }

    public func revealNextHint() {
        guard let card = currentCard, !isCardCompleted else { return }
        let baseline = max(revealedHintTier, requestedHintTargetTier)
        guard baseline < 3 else { return }
        requestedHintTargetTier = min(3, baseline + 1)

        guard hintTask == nil else { return }
        let myGen = generationID
        let token = UUID()
        hintTaskToken = token

        hintTask = Task { @MainActor [weak self] in
            guard let self else { return }
            defer {
                if self.hintTaskToken == token {
                    self.hintTask = nil
                    self.hintTaskToken = nil
                }
            }
            while !Task.isCancelled,
                  myGen == self.generationID,
                  !self.isCardCompleted,
                  self.revealedHintTier < self.requestedHintTargetTier {
                let nextTierValue = self.revealedHintTier + 1
                guard let tier = HintTier(rawValue: nextTierValue) else { break }
                do {
                    let result = try await BackgroundCatalogService.computeHint(analysis: card.analysis, tier: tier)
                    guard !Task.isCancelled, myGen == self.generationID, !self.isCardCompleted else { return }
                    let msg: String
                    switch result {
                    case .unsolvable:
                        msg = "No solution exists for this hand."
                    case let .lastStepOp(_, message),
                         let .firstStep(_, _, _, _, message),
                         let .fullSolution(_, _, message):
                        msg = message
                    }
                    self.revealedHintTier = nextTierValue
                    self.hintMessages.append(msg)
                    self.hapticPulseCount += 1
                } catch {
                    break
                }
            }
        }
    }

    public func claimNoSolution() {
        guard let card = currentCard, !isCardCompleted else { return }
        guard (mode == .playingCardsA10 || mode == .playingCardsAK) && !guaranteedSolvablePlayingCards else {
            return
        }
        if !card.analysis.solvable {
            isCardCompleted = true
            sessionSolvedCount += 1
            hapticSuccessCount += 1
            recordCurrentHandAttempt(solved: true, expr: "No Solution")
            statusBanner = GameStatusBanner(kind: .success, text: "Correct! No solution exists for this hand.")
            scheduleAutoAdvance(generation: generationID)
        } else {
            hapticErrorCount += 1
            statusBanner = GameStatusBanner(
                kind: .warning,
                text: "A solution actually exists! Keep trying or use a Hint."
            )
        }
    }

    public func handleScenePhase(_ phase: ScenePhase) {
        switch phase {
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

        if let started = handActiveStartedAt {
            handActiveAccumulated = handActiveAccumulated + max(.zero, clock.now - started)
            handActiveStartedAt = nil
        }

        if let deadline = advanceDeadline {
            advanceRemaining = max(.zero, deadline - clock.now)
            advanceDeadline = nil
        }
        advanceTask?.cancel()
        advanceTask = nil
        advanceTaskToken = nil

        if mode == .blitz3Min && !blitzEnded {
            if let deadline = blitzDeadline {
                blitzRemaining = max(.zero, deadline - clock.now)
                blitzDeadline = nil
            }
            blitzSessionID &+= 1
            blitzTask?.cancel()
            blitzTask = nil
        }

        if mode == .vsBot {
            switch botState {
            case .thinking:
                if let deadline = botClaimDeadline {
                    botRemainingClaim = max(.zero, deadline - clock.now)
                    botClaimDeadline = nil
                }
            case .claiming:
                if let deadline = botSolveDeadline {
                    botRemainingSolve = max(.zero, deadline - clock.now)
                    botSolveDeadline = nil
                }
            default:
                break
            }
            botTask?.cancel()
            botTask = nil
            botTaskToken = nil
        }
    }

    public func resumeFromBackground() {
        guard isPausedByScene else { return }
        isPausedByScene = false

        if currentCard != nil && !isCardCompleted {
            handActiveStartedAt = clock.now
        }

        if mode == .blitz3Min && !blitzEnded {
            if blitzRemaining <= .zero {
                finishBlitz()
            } else {
                startBlitzClock(preservingRemaining: true)
            }
        }

        if isCardCompleted {
            if let remaining = advanceRemaining, !(mode == .blitz3Min && blitzEnded) {
                scheduleAutoAdvance(generation: generationID, duration: remaining)
            }
        } else if mode == .vsBot {
            resumeBotIfNeeded(generation: generationID)
        }
    }

    /// Exposed for unit testing exact deadline ties (`now == deadline`).
    public func evaluateDeadlinesNow() {
        if mode == .blitz3Min && !blitzEnded, let deadline = blitzDeadline {
            let remaining = deadline - clock.now
            blitzRemaining = max(.zero, remaining)
            if clock.now >= deadline {
                finishBlitz()
            }
        }
    }

    // MARK: - Private

    private func executeMerge(leftId: Int, op: Op, rightId: Int) {
        guard let state = reducerState else { return }
        do {
            let next = try applyStep(state, leftTileId: leftId, op: op, rightTileId: rightId)
            reducerState = next
            selectedLeftTileId = nil
            selectedOp = nil

            switch next.status {
            case .inProgress:
                statusBanner = nil
            case .solved:
                let solvedExpr = next.tiles.first?.expr ?? "24"
                handlePlayerSolved(expr: solvedExpr)
            case .deadEnd:
                let resultVal = next.tiles.first?.value.displayString ?? "?"
                hapticErrorCount += 1
                statusBanner = GameStatusBanner(
                    kind: .warning,
                    text: "Reached \(resultVal) instead of 24. Tap Undo or Reset!"
                )
            }
        } catch let err {
            hapticErrorCount += 1
            selectedLeftTileId = nil
            selectedOp = nil
            switch err.code {
            case .divByZero:
                statusBanner = GameStatusBanner(kind: .error, text: "Cannot divide by zero.")
            case .overflow:
                statusBanner = GameStatusBanner(kind: .error, text: "Number exceeds exact rational bounds.")
            default:
                statusBanner = GameStatusBanner(kind: .error, text: "Invalid move.")
            }
        }
    }

    private func handlePlayerSolved(expr: String) {
        guard let card = currentCard, !isCardCompleted else { return }
        isCardCompleted = true
        hapticSuccessCount += 1
        sessionSolvedCount += 1
        botTask?.cancel()
        botTask = nil
        botTaskToken = nil
        botClaimDeadline = nil
        botSolveDeadline = nil

        let points = max(1, card.displayDots)
        if mode == .blitz3Min {
            blitzScore += points
        } else if mode == .vsBot {
            playerVsBotScore += points
            botState = .passed
        }

        recordCurrentHandAttempt(solved: true, expr: expr)
        statusBanner = GameStatusBanner(kind: .success, text: "Solved! \(expr) = 24")
        scheduleAutoAdvance(generation: generationID)
    }

    private func presentCard(at index: Int, generation: UInt64) {
        guard generation == generationID, index < deckQueue.count else { return }
        let card = deckQueue[index]
        currentCardIndex = index
        currentCard = card
        reducerState = try? createReducerState(card.hand)
        selectedLeftTileId = nil
        selectedOp = nil
        statusBanner = nil
        revealedHintTier = 0
        requestedHintTargetTier = 0
        hintMessages = []
        isCardCompleted = false
        advanceDeadline = nil
        advanceRemaining = nil
        handActiveAccumulated = .zero
        handActiveStartedAt = isPausedByScene ? nil : clock.now

        if mode == .vsBot {
            scheduleBotForCurrentCard(card: card, generation: generation)
        }
    }

    private func scheduleAutoAdvance(generation: UInt64, duration: Duration = SoloGameStore.autoAdvanceDuration) {
        advanceTask?.cancel()
        advanceTask = nil
        advanceTaskToken = nil
        let clampedDuration = max(.zero, duration)
        advanceRemaining = clampedDuration

        if isPausedByScene {
            advanceDeadline = nil
            return
        }

        let deadline = clock.now + clampedDuration
        advanceDeadline = deadline
        if clock.now >= deadline {
            advanceDeadline = nil
            advanceRemaining = nil
            nextHand()
            return
        }

        let token = UUID()
        advanceTaskToken = token
        advanceTask = Task { @MainActor [weak self] in
            guard let self else { return }
            defer {
                if self.advanceTaskToken == token {
                    self.advanceTask = nil
                    self.advanceTaskToken = nil
                }
            }
            do {
                try await self.clock.sleep(until: deadline)
                guard !Task.isCancelled,
                      generation == self.generationID,
                      !self.isPausedByScene else {
                    return
                }
                if self.mode == .blitz3Min && self.blitzEnded {
                    return
                }
                self.advanceDeadline = nil
                self.advanceRemaining = nil
                self.nextHand()
            } catch {
                // Cancelled
            }
        }
    }

    private func startBlitzClock(preservingRemaining: Bool) {
        blitzSessionID &+= 1
        let myBlitzSession = blitzSessionID
        blitzTask?.cancel()
        blitzTask = nil

        if !preservingRemaining {
            blitzRemaining = Self.blitzTotalDuration
        }
        if isPausedByScene {
            blitzDeadline = nil
            return
        }

        let deadline = clock.now + blitzRemaining
        blitzDeadline = deadline

        if clock.now >= deadline {
            finishBlitz()
            return
        }

        blitzTask = Task { @MainActor [weak self] in
            guard let self else { return }
            while !Task.isCancelled, myBlitzSession == self.blitzSessionID, !self.blitzEnded {
                guard let currentDeadline = self.blitzDeadline else { return }
                let rem = currentDeadline - self.clock.now
                if rem <= .zero {
                    self.blitzRemaining = .zero
                    self.finishBlitz()
                    return
                }
                self.blitzRemaining = rem
                let step = min(rem, .milliseconds(250))
                do {
                    try await self.clock.sleep(for: step)
                } catch {
                    return
                }
            }
        }
    }

    private func finishBlitz() {
        blitzEnded = true
        blitzRemaining = .zero
        blitzDeadline = nil
        blitzSessionID &+= 1
        blitzTask?.cancel()
        blitzTask = nil
        dealTask?.cancel()
        dealTask = nil
        advanceTask?.cancel()
        advanceTask = nil
        advanceTaskToken = nil
        advanceDeadline = nil
        advanceRemaining = nil
        isDealing = false
        isCardCompleted = true
        statusBanner = GameStatusBanner(
            kind: .info,
            text: "Time's up! Final Blitz score: \(blitzScore) pts (\(sessionSolvedCount) solved)."
        )
    }

    private func scheduleBotForCurrentCard(card: ActiveDealCard, generation: UInt64) {
        resetBotTurnState()
        let seed = seedGenerator()
        let skill = botSkill
        let hand = card.hand
        let token = UUID()
        botTaskToken = token

        botTask = Task { @MainActor [weak self] in
            guard let self else { return }
            defer {
                if self.botTaskToken == token {
                    self.botTask = nil
                    self.botTaskToken = nil
                }
            }
            do {
                let decision = try await BackgroundCatalogService.computeBotDecision(
                    seed: seed,
                    hand: hand,
                    skill: skill
                )
                guard !Task.isCancelled, generation == self.generationID, !self.isCardCompleted else { return }
                self.botDecision = decision
                guard decision.willSolve else {
                    self.botState = .passed
                    return
                }
                self.botRemainingClaim = .milliseconds(decision.claimTimeMs)
                self.botRemainingSolve = .milliseconds(decision.solveDurationMs)
                self.botState = .thinking
                if !self.isPausedByScene {
                    try await self.runBotPhaseTimers(generation: generation)
                }
            } catch {
                // Cancelled or error
            }
        }
    }

    private func resumeBotIfNeeded(generation: UInt64) {
        guard botTask == nil else { return }
        if botDecision == nil {
            if let card = currentCard {
                scheduleBotForCurrentCard(card: card, generation: generation)
            }
            return
        }
        switch botState {
        case .thinking, .claiming:
            let token = UUID()
            botTaskToken = token
            botTask = Task { @MainActor [weak self] in
                guard let self else { return }
                defer {
                    if self.botTaskToken == token {
                        self.botTask = nil
                        self.botTaskToken = nil
                    }
                }
                do {
                    try await self.runBotPhaseTimers(generation: generation)
                } catch {
                    // Cancelled
                }
            }
        default:
            break
        }
    }

    private func runBotPhaseTimers(generation: UInt64) async throws {
        if botState == .thinking {
            let claimWait = botRemainingClaim ?? .zero
            let deadline = clock.now + claimWait
            botClaimDeadline = deadline
            try await clock.sleep(until: deadline)
            guard !Task.isCancelled, generation == generationID, !isCardCompleted, !isPausedByScene else { return }
            botClaimDeadline = nil
            botRemainingClaim = .zero
            botState = .claiming
        }

        if botState == .claiming {
            let solveWait = botRemainingSolve ?? .zero
            let deadline = clock.now + solveWait
            botSolveDeadline = deadline
            try await clock.sleep(until: deadline)
            guard !Task.isCancelled, generation == generationID, !isCardCompleted, !isPausedByScene else { return }
            botSolveDeadline = nil
            botRemainingSolve = .zero
            completeBotWin(generation: generation)
        }
    }

    private func completeBotWin(generation: UInt64) {
        guard let card = currentCard, !isCardCompleted, generation == generationID else { return }
        isCardCompleted = true
        let expr = botDecision?.chosenSolution?.expr ?? card.analysis.preferredSolution?.expr ?? "24"
        botScore += max(1, card.displayDots)
        botState = .solvedCard(expr: expr)
        hapticErrorCount += 1
        recordCurrentHandAttempt(solved: false, expr: expr)
        statusBanner = GameStatusBanner(
            kind: .warning,
            text: "Bot solved it: \(expr) = 24"
        )
        scheduleAutoAdvance(generation: generation)
    }

    private func resetBotTurnState() {
        botState = .idle
        botDecision = nil
        botClaimDeadline = nil
        botSolveDeadline = nil
        botRemainingClaim = nil
        botRemainingSolve = nil
    }

    private func recordCurrentHandAttempt(solved: Bool, expr: String?) {
        guard let card = currentCard else { return }
        sessionAttemptCount += 1
        let elapsed = currentElapsedMs()
        preferencesStore.recordOutcome(
            mode: mode.persistedMode.rawValue,
            deckType: card.deckType,
            handKey: card.handKey,
            mathDots: card.analysis.difficultyDots,
            solved: solved,
            solveMs: elapsed,
            hintsUsed: revealedHintTier,
            expression: expr
        )
    }

    private func currentElapsedMs() -> Int {
        var total = handActiveAccumulated
        if let started = handActiveStartedAt {
            total = total + max(.zero, clock.now - started)
        }
        let comps = total.components
        let msFromSeconds = comps.seconds * 1000
        let msFromAtto = comps.attoseconds / 1_000_000_000_000_000
        return max(1, Int(msFromSeconds + msFromAtto))
    }

    @discardableResult
    private func bumpGenerationAndCancelHandTasks() -> UInt64 {
        generationID &+= 1
        dealTask?.cancel()
        dealTask = nil
        botTask?.cancel()
        botTask = nil
        botTaskToken = nil
        advanceTask?.cancel()
        advanceTask = nil
        advanceTaskToken = nil
        advanceDeadline = nil
        advanceRemaining = nil
        hintTask?.cancel()
        hintTask = nil
        hintTaskToken = nil
        requestedHintTargetTier = 0
        return generationID
    }

    @discardableResult
    private func bumpGenerationAndCancelAllTasks() -> UInt64 {
        let gen = bumpGenerationAndCancelHandTasks()
        blitzSessionID &+= 1
        blitzTask?.cancel()
        blitzTask = nil
        return gen
    }
}
