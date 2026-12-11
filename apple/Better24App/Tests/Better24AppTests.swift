@testable import Better24
import Better24Engine
import XCTest

@MainActor
final class Better24AppTests: XCTestCase {
    private var tempDir: URL!

    override func setUp() async throws {
        try await super.setUp()
        tempDir = FileManager.default.temporaryDirectory
            .appendingPathComponent("Better24Tests-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: tempDir, withIntermediateDirectories: true)
    }

    override func tearDown() async throws {
        if let tempDir {
            try? FileManager.default.removeItem(at: tempDir)
        }
        try await super.tearDown()
    }

    private func makePersistence() -> LocalPersistenceStore {
        LocalPersistenceStore(fileURL: tempDir.appendingPathComponent("state.json"))
    }

    private func makeClassicCard(_ hand: [Int]) throws -> ActiveDealCard {
        try ActiveDealCard.makeDeterministicClassic(hand: hand)
    }

    private func makePlayingCardHand(_ ranks: [Int], deckType: DeckType = .playingCardsAK) throws -> ActiveDealCard {
        try ActiveDealCard.makeDeterministicPlaying(ranks: ranks, deckType: deckType)
    }

    // MARK: - Deck Manifest & Fallback

    func testManifestIncludesAllFourDecksAndFallbackOnRemovedID() {
        let manifest = DeckThemeCatalog.loadManifest(from: Bundle(for: AppPreferencesStore.self))
        let ids = Set(manifest.decks.map(\.id))
        XCTAssertTrue(ids.contains("linen-classic"))
        XCTAssertTrue(ids.contains("midnight-deco"))
        XCTAssertTrue(ids.contains("retro-90s"))
        XCTAssertTrue(ids.contains("botanical-salon"))
        XCTAssertTrue(manifest.accessibility.sixNineUnderline)

        let fallback = DeckThemeCatalog.resolveDeck(id: "nonexistent-removed-deck", in: manifest)
        XCTAssertEqual(fallback.id, "linen-classic")
    }

    // MARK: - Local Persistence & Corrupt Recovery (P2-A3)

    func testPersistenceRoundTripAnd500RecordBound() throws {
        let store = makePersistence()
        var state = PersistedAppState.default
        state.preferences.selectedDeckId = "midnight-deco"
        state.preferences.tableSurfaceStyle = .retroTabletop

        for i in 0..<550 {
            state.history.append(
                PersistedGameRecord(
                    timestampEpochMs: Int64(1_700_000_000_000 + i),
                    mode: "classic_1_9",
                    deckType: DeckType.classic1to9.rawValue,
                    handKey: "3,3,8,8",
                    mathDots: 3,
                    solved: true,
                    solveMs: 1200 + i,
                    hintsUsed: 0,
                    expression: "8 / (3 - 8 / 3)"
                )
            )
            state.telemetry.append(
                PersistedTelemetryEntry(
                    handKey: "3,3,8,8",
                    deckType: DeckType.classic1to9.rawValue,
                    mathDots: 3,
                    solveMs: 1200 + i,
                    hintsUsed: 0,
                    solved: true
                )
            )
        }

        try store.save(state)
        let loaded = store.load()
        XCTAssertFalse(loaded.recoveredFromCorruption)
        XCTAssertEqual(loaded.state.preferences.selectedDeckId, "midnight-deco")
        XCTAssertEqual(loaded.state.preferences.tableSurfaceStyle, .retroTabletop)
        XCTAssertEqual(loaded.state.history.count, PersistedAppState.maxHistoryRecords)
        XCTAssertEqual(loaded.state.history.first?.solveMs, 1250)
        XCTAssertEqual(loaded.state.telemetry.count, PersistedAppState.maxTelemetryRecords)
    }

    func testPersistenceRecoversFromCorruptTruncatedEmptyAndOldSchemaFiles() throws {
        let store = makePersistence()

        // 1. Corrupt JSON
        try Data("{not valid json!!!".utf8).write(to: store.fileURL, options: .atomic)
        let corruptResult = store.load()
        XCTAssertTrue(corruptResult.recoveredFromCorruption)
        XCTAssertEqual(corruptResult.recoveryReason, "corrupt_json")
        XCTAssertEqual(corruptResult.state.schemaVersion, PersistedAppState.currentSchemaVersion)

        // 2. Truncated JSON
        let validBytes = try JSONEncoder().encode(PersistedAppState.default)
        let truncated = validBytes.prefix(validBytes.count / 2)
        try truncated.write(to: store.fileURL, options: .atomic)
        let truncatedResult = store.load()
        XCTAssertTrue(truncatedResult.recoveredFromCorruption)

        // 3. Empty file
        try Data().write(to: store.fileURL, options: .atomic)
        let emptyResult = store.load()
        XCTAssertTrue(emptyResult.recoveredFromCorruption)
        XCTAssertEqual(emptyResult.recoveryReason, "empty_file")

        // 4. Older schema version
        var oldSchema = PersistedAppState.default
        oldSchema.schemaVersion = 0
        try JSONEncoder().encode(oldSchema).write(to: store.fileURL, options: .atomic)
        let oldSchemaResult = store.load()
        XCTAssertTrue(oldSchemaResult.recoveredFromCorruption)
        XCTAssertEqual(oldSchemaResult.recoveryReason, "unsupported_schema_0")
    }

    func testPersistenceFallsBackSafelyWhenSavedDeckIDIsRemoved() throws {
        let store = makePersistence()
        var state = PersistedAppState.default
        state.preferences.selectedDeckId = "retired-deck-999"
        let data = try JSONEncoder().encode(state)
        try data.write(to: store.fileURL, options: .atomic)

        let loaded = store.load()
        XCTAssertFalse(loaded.recoveredFromCorruption)
        XCTAssertEqual(loaded.state.preferences.selectedDeckId, "linen-classic")
    }

    // MARK: - Clock Deadline Ties, Stale Bot Callback, Background/Resume (P2-A2)

    func testBlitzExactDeadlineTieExpiresDeterministically() async throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let solo = SoloGameStore(preferencesStore: prefs, clock: clock, seedGenerator: { 42 })
        solo.mode = .blitz3Min

        let card = try makeClassicCard([3, 3, 8, 8])
        solo.loadDeterministicCardsForTesting([card], startBlitz: true)
        XCTAssertFalse(solo.blitzEnded)
        XCTAssertEqual(solo.blitzDeadline, .seconds(180))

        // 1ms before deadline: still alive
        clock.advance(by: .milliseconds(179_999))
        await Task.yield()
        solo.evaluateDeadlinesNow()
        XCTAssertFalse(solo.blitzEnded)

        // Exact tie now == deadline: expires deterministically
        clock.advance(by: .milliseconds(1))
        await Task.yield()
        solo.evaluateDeadlinesNow()
        XCTAssertTrue(solo.blitzEnded)
        XCTAssertEqual(solo.blitzRemaining, .zero)
    }

    func testBlitzBackgroundPauseAndResumeReconcilesWithoutInstantLoss() async throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let solo = SoloGameStore(preferencesStore: prefs, clock: clock, seedGenerator: { 42 })
        solo.mode = .blitz3Min

        let card = try makeClassicCard([3, 3, 8, 8])
        solo.loadDeterministicCardsForTesting([card], startBlitz: true)

        // Play 50s -> 130s left
        clock.advance(by: .seconds(50))
        await Task.yield()

        // Background for 250s (longer than total 180s!)
        solo.pauseForBackground()
        clock.advance(by: .seconds(250))
        await Task.yield()
        XCTAssertFalse(solo.blitzEnded, "Paused Blitz must NOT expire in background")
        XCTAssertEqual(solo.blitzRemaining, .seconds(130))

        // Resume -> still 130s remaining
        solo.resumeFromBackground()
        XCTAssertFalse(solo.blitzEnded)
        XCTAssertEqual(solo.blitzRemaining, .seconds(130))

        // Advance remaining 130s -> expires at exact deadline
        clock.advance(by: .seconds(130))
        await Task.yield()
        solo.evaluateDeadlinesNow()
        XCTAssertTrue(solo.blitzEnded)
    }

    func testStaleBotCallbackAfterResetIsIgnoredCleanly() async throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let solo = SoloGameStore(preferencesStore: prefs, clock: clock, seedGenerator: { 1 })
        solo.mode = .vsBot
        solo.botSkill = .master

        let card1 = try makeClassicCard([1, 2, 3, 4])
        solo.loadDeterministicCardsForTesting([card1])

        // Wait until off-main-actor bot decision schedules thinking timer
        for _ in 0..<20 where solo.botState == .idle {
            try await Task.sleep(for: .milliseconds(10))
        }
        XCTAssertEqual(solo.botState, .thinking)
        let genBeforeReset = solo.generationID

        // User starts a new deal in Classic mode before bot timers fire
        solo.switchMode(.classic1to9)
        XCTAssertGreaterThan(solo.generationID, genBeforeReset)
        XCTAssertEqual(solo.botState, .idle)

        // Advance fake clock well past any master bot claim+solve delay
        clock.advance(by: .seconds(30))
        await Task.yield()

        // Stale bot timer MUST NOT score or overwrite the new session
        XCTAssertEqual(solo.botScore, 0)
        XCTAssertEqual(solo.botState, .idle)
    }

    // MARK: - D327 Remediation Regression Tests (B1, B2, B3, Hint Guard)

    func testBlitzDeadlineRemainsAnchoredAcrossTenRapidSkipAndNextHandCalls() async throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let solo = SoloGameStore(preferencesStore: prefs, clock: clock, seedGenerator: { 42 })
        solo.mode = .blitz3Min

        let cards = try (0..<15).map { _ in try makeClassicCard([1, 2, 3, 4]) }
        solo.loadDeterministicCardsForTesting(cards, startBlitz: true)
        let initialDeadline = try XCTUnwrap(solo.blitzDeadline)
        XCTAssertEqual(initialDeadline, .seconds(180))

        for step in 1...10 {
            clock.advance(by: .milliseconds(200))
            await Task.yield()
            if step.isMultiple(of: 2) {
                solo.nextHand()
            } else {
                solo.skipHand()
            }
            XCTAssertEqual(solo.blitzDeadline, initialDeadline, "blitzDeadline must never drift on skip/nextHand")
            XCTAssertEqual(solo.blitzRemaining, .seconds(180) - .milliseconds(200 * step))
            XCTAssertFalse(solo.blitzEnded)
        }

        XCTAssertEqual(clock.now, .seconds(2))
        XCTAssertEqual(solo.currentCardIndex, 10)

        // Advance to 179.999s (1ms before exact 180.0s deadline)
        clock.advance(by: .milliseconds(177_999))
        await Task.yield()
        solo.evaluateDeadlinesNow()
        XCTAssertFalse(solo.blitzEnded)
        XCTAssertEqual(solo.blitzRemaining, .milliseconds(1))

        // Advance final 1ms to exact 180.0s monotonic time
        clock.advance(by: .milliseconds(1))
        await Task.yield()
        solo.evaluateDeadlinesNow()
        XCTAssertTrue(solo.blitzEnded)
        XCTAssertEqual(solo.blitzRemaining, .zero)
        XCTAssertNil(solo.blitzDeadline)
    }

    func testBotPauseAndResumeDuringPostSolveAutoAdvance() async throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let solo = SoloGameStore(preferencesStore: prefs, clock: clock, seedGenerator: { 7 })
        solo.mode = .vsBot
        solo.botSkill = .master

        let card1 = try makeClassicCard([1, 2, 3, 4])
        let card2 = try makeClassicCard([1, 2, 3, 4])
        solo.loadDeterministicCardsForTesting([card1, card2])

        // Player solves card 1 immediately ([1,2,3,4] -> 1*2=2 => [3,4,2], 3*4=12 => [2,12], 2*12=24)
        solo.selectTileByPosition(0)
        solo.tapOperator(.mul)
        solo.selectTileByPosition(1)
        solo.selectTileByPosition(0)
        solo.tapOperator(.mul)
        solo.selectTileByPosition(1)
        solo.selectTileByPosition(0)
        solo.tapOperator(.mul)
        solo.selectTileByPosition(1)
        XCTAssertTrue(solo.isCardCompleted)
        XCTAssertEqual(solo.playerVsBotScore, 1)

        // Advance 500ms into 1500ms auto-advance, then pause
        clock.advance(by: .milliseconds(500))
        await Task.yield()
        solo.pauseForBackground()

        // Advance 200s while paused -> must NOT advance to card 2
        clock.advance(by: .seconds(200))
        await Task.yield()
        XCTAssertEqual(solo.currentCardIndex, 0)
        XCTAssertEqual(solo.botScore, 0)

        // Resume -> remaining 1000ms auto-advance fires cleanly
        solo.resumeFromBackground()
        clock.advance(by: .milliseconds(999))
        await Task.yield()
        XCTAssertEqual(solo.currentCardIndex, 0)

        clock.advance(by: .milliseconds(1))
        for _ in 0..<20 where solo.currentCardIndex == 0 {
            await Task.yield()
        }
        XCTAssertEqual(solo.currentCardIndex, 1)
        XCTAssertFalse(solo.isCardCompleted)

        // Wait for bot decision on card 2, then advance fake clock through claim + solve
        for _ in 0..<40 where solo.botState == .idle {
            try await Task.sleep(for: .milliseconds(10))
        }
        let decision = try XCTUnwrap(solo.botDecision)
        XCTAssertTrue(decision.willSolve)
        XCTAssertEqual(solo.botState, .thinking)

        clock.advance(by: .milliseconds(decision.claimTimeMs))
        for _ in 0..<20 where solo.botState == .thinking {
            await Task.yield()
        }
        XCTAssertEqual(solo.botState, .claiming)

        clock.advance(by: .milliseconds(decision.solveDurationMs))
        for _ in 0..<20 where solo.botState == .claiming {
            await Task.yield()
        }
        XCTAssertEqual(solo.botScore, 1)
        if case .solvedCard = solo.botState {
            // Expected
        } else {
            XCTFail("Expected bot to reach solvedCard state, got \(solo.botState)")
        }
    }

    func testBotPauseAndResumeWhileDecisionInFlight() async throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let solo = SoloGameStore(preferencesStore: prefs, clock: clock, seedGenerator: { 11 })
        solo.mode = .vsBot
        solo.botSkill = .master

        let card1 = try makeClassicCard([1, 2, 3, 4])
        solo.loadDeterministicCardsForTesting([card1])

        // Pause immediately while botDecision computation is still in flight
        XCTAssertNil(solo.botDecision)
        XCTAssertEqual(solo.botState, .idle)
        solo.pauseForBackground()

        try await Task.sleep(for: .milliseconds(30))
        clock.advance(by: .seconds(200))
        await Task.yield()
        XCTAssertNil(solo.botDecision)
        XCTAssertEqual(solo.botState, .idle)
        XCTAssertEqual(solo.botScore, 0)
        XCTAssertTrue(prefs.history.isEmpty)

        // Resume -> recomputes bot decision and runs claim/solve timers cleanly
        solo.resumeFromBackground()
        for _ in 0..<40 where solo.botState == .idle {
            try await Task.sleep(for: .milliseconds(10))
        }
        let decision = try XCTUnwrap(solo.botDecision)
        XCTAssertTrue(decision.willSolve)
        XCTAssertEqual(solo.botState, .thinking)

        clock.advance(by: .milliseconds(decision.claimTimeMs))
        for _ in 0..<20 where solo.botState == .thinking {
            await Task.yield()
        }
        XCTAssertEqual(solo.botState, .claiming)

        clock.advance(by: .milliseconds(decision.solveDurationMs))
        for _ in 0..<20 where solo.botState == .claiming {
            await Task.yield()
        }
        XCTAssertEqual(solo.botScore, 1)
        if case .solvedCard = solo.botState {
            // Expected
        } else {
            XCTFail("Expected bot to reach solvedCard state, got \(solo.botState)")
        }
    }

    func testDestinationSwitchPausesInactiveStoreWithoutPhantomHistoryScoresOrDrift() async throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let solo = SoloGameStore(preferencesStore: prefs, clock: clock, seedGenerator: { 13 })
        let tabletop = TabletopStore(preferencesStore: prefs, clock: clock, seedGenerator: { 17 })

        // 1. Solo vsBot active -> switch to Tabletop -> advance 200s -> 0 phantom history, 0 bot score
        prefs.switchDestination(.solo, soloStore: solo, tabletopStore: tabletop)
        solo.switchMode(.vsBot)
        solo.botSkill = .master
        let card = try makeClassicCard([1, 2, 3, 4])
        solo.loadDeterministicCardsForTesting([card])

        for _ in 0..<40 where solo.botState == .idle {
            try await Task.sleep(for: .milliseconds(10))
        }
        XCTAssertEqual(solo.botState, .thinking)

        prefs.switchDestination(.tabletop, soloStore: solo, tabletopStore: tabletop)
        XCTAssertTrue(solo.isPausedByScene)
        XCTAssertFalse(tabletop.isPausedByScene)
        XCTAssertEqual(prefs.preferences.lastGameMode, .tabletop)

        clock.advance(by: .seconds(200))
        await Task.yield()
        XCTAssertEqual(solo.botScore, 0)
        XCTAssertEqual(solo.botState, .thinking)
        XCTAssertTrue(prefs.history.isEmpty)

        // Switching back to Solo restores persisted solo mode & resumes bot cleanly
        prefs.switchDestination(.solo, soloStore: solo, tabletopStore: tabletop)
        XCTAssertFalse(solo.isPausedByScene)
        XCTAssertTrue(tabletop.isPausedByScene)
        XCTAssertEqual(prefs.preferences.lastGameMode, .vsBot)

        // 2. Solo Blitz active -> switch to Tabletop -> advance 200s -> 0 deadline drift
        solo.switchMode(.blitz3Min)
        solo.loadDeterministicCardsForTesting([card], startBlitz: true)
        clock.advance(by: .seconds(30))
        await Task.yield()
        XCTAssertEqual(solo.blitzRemaining, .seconds(150))

        prefs.switchDestination(.tabletop, soloStore: solo, tabletopStore: tabletop)
        clock.advance(by: .seconds(200))
        await Task.yield()
        XCTAssertFalse(solo.blitzEnded)
        XCTAssertEqual(solo.blitzRemaining, .seconds(150))
        XCTAssertTrue(prefs.history.isEmpty)

        prefs.switchDestination(.solo, soloStore: solo, tabletopStore: tabletop)
        XCTAssertEqual(solo.blitzDeadline, clock.now + .seconds(150))

        // 3. Vice versa: Tabletop claimed -> switch to Solo -> advance 200s -> 0 lockout, 0 shot-clock drift
        prefs.switchDestination(.tabletop, soloStore: solo, tabletopStore: tabletop)
        tabletop.loadDeterministicMatchForTesting(cards: [card], seatCount: 4, targetScore: 10)
        tabletop.claim(seatId: 0)
        clock.advance(by: .seconds(5))
        await Task.yield()
        XCTAssertEqual(tabletop.shotClockRemaining, .seconds(10))

        prefs.switchDestination(.solo, soloStore: solo, tabletopStore: tabletop)
        XCTAssertTrue(tabletop.isPausedByScene)
        XCTAssertFalse(solo.isPausedByScene)

        clock.advance(by: .seconds(200))
        await Task.yield()
        XCTAssertEqual(tabletop.phase, .claimed(seatId: 0))
        XCTAssertEqual(tabletop.shotClockRemaining, .seconds(10))
        XCTAssertFalse(tabletop.seats[0].isLockedOutForCurrentCard)
        XCTAssertTrue(prefs.history.isEmpty)

        prefs.switchDestination(.tabletop, soloStore: solo, tabletopStore: tabletop)
        XCTAssertEqual(tabletop.shotClockDeadline, clock.now + .seconds(10))
    }

    func testRapidHintDoubleTapRevealsTierOneThenTierTwoWithoutDuplicates() async throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let solo = SoloGameStore(preferencesStore: prefs, clock: clock, seedGenerator: { 5 })
        let card = try makeClassicCard([3, 3, 8, 8])
        solo.loadDeterministicCardsForTesting([card])

        // Two rapid taps before async hint returns
        solo.revealNextHint()
        solo.revealNextHint()

        for _ in 0..<40 where solo.revealedHintTier < 2 {
            try await Task.sleep(for: .milliseconds(10))
        }
        XCTAssertEqual(solo.revealedHintTier, 2)
        XCTAssertEqual(solo.hintMessages.count, 2)
        XCTAssertTrue(solo.hintMessages[0].hasPrefix("Final step uses"))
        XCTAssertTrue(solo.hintMessages[1].hasPrefix("Try combining"))
        XCTAssertNotEqual(solo.hintMessages[0], solo.hintMessages[1])
    }

    func testSoloTileMergingSolvesFractional8383AndRejectsInvalidNoSolutionClaim() throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let solo = SoloGameStore(preferencesStore: prefs, clock: clock, seedGenerator: { 7 })

        // Test unsolvable playing card [1, 1, 1, 1]
        solo.mode = .playingCardsAK
        solo.guaranteedSolvablePlayingCards = false
        let unsolvable = try makePlayingCardHand([1, 1, 1, 1])
        XCTAssertEqual(unsolvable.displayDots, 0)
        solo.loadDeterministicCardsForTesting([unsolvable])
        solo.claimNoSolution()
        XCTAssertTrue(solo.isCardCompleted)
        XCTAssertEqual(solo.sessionSolvedCount, 1)
        XCTAssertEqual(prefs.history.last?.mathDots, 0)
        XCTAssertTrue(prefs.telemetry.isEmpty, "Unsolvable hands must not record bogus mathDots telemetry")

        // Test solvable playing card [3, 3, 8, 8] rejects No Solution claim, then solves via tile merging
        let solvable = try makePlayingCardHand([3, 3, 8, 8])
        solo.loadDeterministicCardsForTesting([solvable])
        solo.claimNoSolution()
        XCTAssertFalse(solo.isCardCompleted)

        // 8 / 3 -> 8/3
        solo.selectTileByPosition(2)
        solo.tapOperator(.div)
        solo.selectTileByPosition(0)
        XCTAssertEqual(solo.reducerState?.tiles.first?.value.displayString, "8/3")

        // 3 - 8/3 -> 1/3
        solo.selectTileByPosition(1)
        solo.tapOperator(.sub)
        solo.selectTileByPosition(0)
        XCTAssertEqual(solo.reducerState?.tiles.first?.value.displayString, "1/3")

        // 8 / (1/3) -> 24
        solo.selectTileByPosition(1)
        solo.tapOperator(.div)
        solo.selectTileByPosition(0)
        XCTAssertTrue(solo.isCardCompleted)
        XCTAssertEqual(solo.sessionSolvedCount, 2)
    }

    // MARK: - Tabletop Claim, Exact Shot-Clock Tie, Forfeit, All-Forfeit, Rematch

    func testTabletopClaimExactShotClockTieForfeitAllForfeitAndRematch() async throws {
        let clock = FakeMonotonicClock()
        let prefs = AppPreferencesStore(persistence: makePersistence())
        let tabletop = TabletopStore(preferencesStore: prefs, clock: clock, seedGenerator: { 99 })

        let card1 = try makeClassicCard([3, 3, 8, 8]) // 3 dots
        let card2 = try makeClassicCard([1, 2, 3, 4]) // 1 dot
        tabletop.loadDeterministicMatchForTesting(cards: [card1, card2], seatCount: 3, targetScore: 3)

        XCTAssertEqual(tabletop.seats.map(\.edge), [.bottom, .left, .top])
        XCTAssertEqual(tabletop.seats.map(\.edge.rotationDegrees), [0, 90, 180])

        // Seat 0 claims, then hits exact 15s shot clock tie -> locks out seat 0, reopens card!
        tabletop.claim(seatId: 0)
        XCTAssertEqual(tabletop.phase, .claimed(seatId: 0))
        clock.advance(by: .seconds(15))
        await Task.yield()
        tabletop.evaluateShotClockDeadlineNow()
        XCTAssertEqual(tabletop.phase, .openForClaims)
        XCTAssertTrue(tabletop.seats[0].isLockedOutForCurrentCard)
        XCTAssertFalse(tabletop.seats[1].isLockedOutForCurrentCard)

        // Seat 0 cannot re-claim while locked out
        tabletop.claim(seatId: 0)
        XCTAssertEqual(tabletop.phase, .openForClaims)

        // Seat 1 claims, pauses in background for 60s (stays claimed!), resumes, then manually forfeits
        tabletop.claim(seatId: 1)
        clock.advance(by: .seconds(5))
        tabletop.pauseForBackground()
        clock.advance(by: .seconds(60))
        await Task.yield()
        XCTAssertEqual(tabletop.phase, .claimed(seatId: 1))
        tabletop.resumeFromBackground()
        XCTAssertEqual(tabletop.shotClockRemaining, .seconds(10))

        tabletop.forfeitActiveClaim()
        XCTAssertTrue(tabletop.seats[1].isLockedOutForCurrentCard)
        XCTAssertEqual(tabletop.phase, .openForClaims)

        // Seat 2 forfeits -> all forfeited!
        tabletop.claim(seatId: 2)
        tabletop.forfeitActiveClaim()
        if case let .allForfeited(expr) = tabletop.phase {
            XCTAssertEqual(expr, "8 / (3 - 8 / 3)")
        } else {
            XCTFail("Expected allForfeited phase")
        }

        // Next round -> all lockouts cleared; Seat 1 solves [1,2,3,4]
        tabletop.nextRound()
        XCTAssertEqual(tabletop.phase, .openForClaims)
        XCTAssertFalse(tabletop.seats.contains(where: \.isLockedOutForCurrentCard))

        // Switch to 4 seats and solve for target=1 to test matchFinished & rematch
        tabletop.loadDeterministicMatchForTesting(cards: [card1], seatCount: 4, targetScore: 2)
        XCTAssertEqual(tabletop.seats.map(\.edge), [.bottom, .left, .top, .right])
        tabletop.claim(seatId: 3) // East (270°)
        tabletop.selectTileByPosition(2)
        tabletop.tapOperator(.div)
        tabletop.selectTileByPosition(0)
        tabletop.selectTileByPosition(1)
        tabletop.tapOperator(.sub)
        tabletop.selectTileByPosition(0)
        tabletop.selectTileByPosition(1)
        tabletop.tapOperator(.div)
        tabletop.selectTileByPosition(0)

        XCTAssertEqual(tabletop.phase, .matchFinished(winnerSeatIds: [3]))
        XCTAssertEqual(tabletop.seats[3].score, 3)

        tabletop.loadDeterministicMatchForTesting(cards: [card2], seatCount: 4, targetScore: 10)
        XCTAssertEqual(tabletop.seats.map(\.score), [0, 0, 0, 0])
    }

    // MARK: - Keyboard Shortcut Classifier & Repeat Suppression (P2-A4)

    func testKeyboardShortcutsSuppressRepeatsAndTextFieldFocus() {
        XCTAssertEqual(
            KeyboardInputGuard.classifySoloKey(character: "1", isRepeat: false, isEditingText: false),
            .selectTile(0)
        )
        XCTAssertEqual(
            KeyboardInputGuard.classifySoloKey(character: "+", isRepeat: false, isEditingText: false),
            .selectOp(.add)
        )
        XCTAssertNil(
            KeyboardInputGuard.classifySoloKey(character: "1", isRepeat: true, isEditingText: false),
            "Key repeats must be suppressed"
        )
        XCTAssertNil(
            KeyboardInputGuard.classifySoloKey(character: "1", isRepeat: false, isEditingText: true),
            "Shortcuts must be disabled while editing text"
        )

        XCTAssertEqual(
            KeyboardInputGuard.classifyTabletopBuzzer(character: "q", isRepeat: false, isEditingText: false),
            "Q"
        )
        XCTAssertNil(
            KeyboardInputGuard.classifyTabletopBuzzer(character: "q", isRepeat: true, isEditingText: false)
        )
        XCTAssertNil(
            KeyboardInputGuard.classifyTabletopBuzzer(character: "m", isRepeat: false, isEditingText: true)
        )
    }
}
