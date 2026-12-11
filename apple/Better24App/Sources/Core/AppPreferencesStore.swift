import Better24Engine
import Foundation
import Observation

public enum AppDestination: String, Sendable, Equatable, CaseIterable, Identifiable {
    case solo
    case tabletop

    public var id: String { rawValue }

    public var displayName: String {
        switch self {
        case .solo: return "Solo & Arena"
        case .tabletop: return "Tabletop"
        }
    }
}

@Observable
@MainActor
public final class AppPreferencesStore {
    public let manifest: DeckManifest
    public let persistence: LocalPersistenceStore

    public var preferences: PersistedPreferences
    public var history: [PersistedGameRecord]
    public var telemetry: [PersistedTelemetryEntry]
    public var telemetrySummary: TelemetrySummary?
    public var recoveryNotice: String?
    public var destination: AppDestination = .solo

    public init(
        persistence: LocalPersistenceStore = LocalPersistenceStore(),
        manifest: DeckManifest = DeckThemeCatalog.loadManifest()
    ) {
        self.persistence = persistence
        self.manifest = manifest

        let loaded = persistence.load()
        self.preferences = loaded.state.preferences
        self.history = loaded.state.history
        self.telemetry = loaded.state.telemetry
        self.destination = loaded.state.preferences.lastGameMode == .tabletop ? .tabletop : .solo
        if loaded.recoveredFromCorruption {
            self.recoveryNotice = "Recovered local save data after detecting a corrupt or outdated save file."
        }
        refreshTelemetrySummary()
    }

    public var activeDeck: DeckTheme {
        DeckThemeCatalog.resolveDeck(id: preferences.selectedDeckId, in: manifest)
    }

    public var tableSurfaceStyle: TableSurfaceStyle {
        get { preferences.tableSurfaceStyle }
        set {
            preferences.tableSurfaceStyle = newValue
            saveNow()
        }
    }

    public func selectDeck(id: String) {
        let resolved = DeckThemeCatalog.resolveDeck(id: id, in: manifest)
        preferences.selectedDeckId = resolved.id
        saveNow()
    }

    public func selectDeckByIndex(_ index: Int) {
        guard index >= 0, index < manifest.decks.count else { return }
        selectDeck(id: manifest.decks[index].id)
    }

    public func updateLastMode(_ mode: PersistedGameMode) {
        preferences.lastGameMode = mode
        saveNow()
    }

    public func updateBotSkill(_ skill: PersistedBotSkill) {
        preferences.botSkill = skill
        saveNow()
    }

    public func updateGuaranteedSolvable(_ enabled: Bool) {
        preferences.guaranteedSolvablePlayingCards = enabled
        saveNow()
    }

    public func updateClassicFilter(_ dots: Int?) {
        preferences.classicDifficultyFilter = dots
        saveNow()
    }

    public func updateTabletopSettings(seatCount: Int, targetScore: Int, playerNames: [String]) {
        preferences.tabletopSeatCount = min(4, max(2, seatCount))
        preferences.tabletopTargetScore = max(1, targetScore)
        preferences.tabletopPlayerNames = playerNames
        saveNow()
    }

    public func recordOutcome(
        mode: String,
        deckType: DeckType,
        handKey: String,
        mathDots: Int,
        solved: Bool,
        solveMs: Int,
        hintsUsed: Int,
        expression: String?,
        winnerLabel: String? = nil
    ) {
        let clampedMs = max(1, solveMs)
        let clampedDots = min(3, max(1, mathDots))
        let clampedHints = min(3, max(0, hintsUsed))
        let nowMs = Int64(Date().timeIntervalSince1970 * 1000)

        let record = PersistedGameRecord(
            timestampEpochMs: nowMs,
            mode: mode,
            deckType: deckType.rawValue,
            handKey: handKey,
            mathDots: clampedDots,
            solved: solved,
            solveMs: clampedMs,
            hintsUsed: clampedHints,
            expression: expression,
            winnerLabel: winnerLabel
        )
        history.append(record)
        if history.count > PersistedAppState.maxHistoryRecords {
            history = Array(history.suffix(PersistedAppState.maxHistoryRecords))
        }

        if isValidHandKey(handKey) {
            let tel = PersistedTelemetryEntry(
                handKey: handKey,
                deckType: deckType.rawValue,
                mathDots: clampedDots,
                solveMs: clampedMs,
                hintsUsed: clampedHints,
                solved: solved
            )
            telemetry.append(tel)
            if telemetry.count > PersistedAppState.maxTelemetryRecords {
                telemetry = Array(telemetry.suffix(PersistedAppState.maxTelemetryRecords))
            }
        }

        saveNow()
        refreshTelemetrySummary()
    }

    public func clearHistoryAndTelemetry() {
        history = []
        telemetry = []
        telemetrySummary = nil
        saveNow()
    }

    public func refreshTelemetrySummary() {
        let snapshot = telemetry
        Task { @MainActor [weak self] in
            let summary = await BackgroundCatalogService.computeTelemetrySummary(entries: snapshot)
            self?.telemetrySummary = summary
        }
    }

    public func saveNow() {
        let state = PersistedAppState(
            schemaVersion: PersistedAppState.currentSchemaVersion,
            preferences: preferences,
            history: history,
            telemetry: telemetry
        )
        try? persistence.save(state)
    }
}
