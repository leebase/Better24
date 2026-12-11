import Better24Engine
import Foundation

public enum PersistedGameMode: String, Codable, Sendable, CaseIterable, Identifiable {
    case classic1to9 = "classic_1_9"
    case playingCardsA10 = "playing_cards_a10"
    case playingCardsAK = "playing_cards_ak"
    case blitz3Min = "blitz_3m"
    case daily10 = "daily_10"
    case vsBot = "vs_bot"
    case tabletop = "tabletop"

    public var id: String { rawValue }
}

public enum PersistedBotSkill: String, Codable, Sendable, CaseIterable, Identifiable {
    case easy
    case medium
    case hard
    case master

    public var id: String { rawValue }

    public var engineSkill: BotSkillLevel {
        switch self {
        case .easy: return .easy
        case .medium: return .medium
        case .hard: return .hard
        case .master: return .master
        }
    }

    public var displayName: String {
        rawValue.capitalized
    }
}

public struct PersistedPreferences: Codable, Sendable, Equatable {
    public var selectedDeckId: String
    public var tableSurfaceStyle: TableSurfaceStyle
    public var lastGameMode: PersistedGameMode
    public var botSkill: PersistedBotSkill
    public var guaranteedSolvablePlayingCards: Bool
    public var classicDifficultyFilter: Int?
    public var tabletopSeatCount: Int
    public var tabletopTargetScore: Int
    public var tabletopPlayerNames: [String]

    public static let `default` = PersistedPreferences(
        selectedDeckId: DeckThemeCatalog.fallbackDeckID,
        tableSurfaceStyle: .modernClean,
        lastGameMode: .classic1to9,
        botSkill: .medium,
        guaranteedSolvablePlayingCards: true,
        classicDifficultyFilter: nil,
        tabletopSeatCount: 4,
        tabletopTargetScore: 10,
        tabletopPlayerNames: ["South", "West", "North", "East"]
    )
}

public struct PersistedGameRecord: Codable, Sendable, Equatable, Identifiable {
    public let id: UUID
    public let timestampEpochMs: Int64
    public let mode: String
    public let deckType: String
    public let handKey: String
    public let mathDots: Int
    public let solved: Bool
    public let solveMs: Int
    public let hintsUsed: Int
    public let expression: String?
    public let winnerLabel: String?

    public init(
        id: UUID = UUID(),
        timestampEpochMs: Int64,
        mode: String,
        deckType: String,
        handKey: String,
        mathDots: Int,
        solved: Bool,
        solveMs: Int,
        hintsUsed: Int,
        expression: String?,
        winnerLabel: String? = nil
    ) {
        self.id = id
        self.timestampEpochMs = timestampEpochMs
        self.mode = mode
        self.deckType = deckType
        self.handKey = handKey
        self.mathDots = mathDots
        self.solved = solved
        self.solveMs = solveMs
        self.hintsUsed = hintsUsed
        self.expression = expression
        self.winnerLabel = winnerLabel
    }
}

public struct PersistedTelemetryEntry: Codable, Sendable, Equatable {
    public let handKey: String
    public let deckType: String
    public let mathDots: Int
    public let solveMs: Int
    public let hintsUsed: Int
    public let solved: Bool

    public init(
        handKey: String,
        deckType: String,
        mathDots: Int,
        solveMs: Int,
        hintsUsed: Int,
        solved: Bool
    ) {
        self.handKey = handKey
        self.deckType = deckType
        self.mathDots = mathDots
        self.solveMs = solveMs
        self.hintsUsed = hintsUsed
        self.solved = solved
    }

    public func toEngineSolveRecord() -> SolveRecord? {
        guard let deck = DeckType(rawValue: deckType) else { return nil }
        let candidate = SolveRecord(
            handKey: handKey,
            deckType: deck,
            mathDots: mathDots,
            solveMs: solveMs,
            hintsUsed: hintsUsed,
            solved: solved
        )
        return try? validateSolveRecord(candidate)
    }
}

public struct PersistedAppState: Codable, Sendable, Equatable {
    public static let currentSchemaVersion = 1
    public static let maxHistoryRecords = 500
    public static let maxTelemetryRecords = 500

    public var schemaVersion: Int
    public var preferences: PersistedPreferences
    public var history: [PersistedGameRecord]
    public var telemetry: [PersistedTelemetryEntry]

    public static let `default` = PersistedAppState(
        schemaVersion: currentSchemaVersion,
        preferences: .default,
        history: [],
        telemetry: []
    )
}

public struct PersistenceLoadResult: Sendable, Equatable {
    public let state: PersistedAppState
    public let recoveredFromCorruption: Bool
    public let recoveryReason: String?
}

public final class LocalPersistenceStore: Sendable {
    public let fileURL: URL
    private let manifest: DeckManifest

    public init(fileURL: URL? = nil, manifest: DeckManifest = DeckThemeCatalog.loadManifest()) {
        if let fileURL {
            self.fileURL = fileURL
        } else {
            let appSupport = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
                ?? FileManager.default.temporaryDirectory
            self.fileURL = appSupport
                .appendingPathComponent("Better24", isDirectory: true)
                .appendingPathComponent("better24-state-v1.json", isDirectory: false)
        }
        self.manifest = manifest
    }

    public func load() -> PersistenceLoadResult {
        guard FileManager.default.fileExists(atPath: fileURL.path) else {
            return PersistenceLoadResult(
                state: .default,
                recoveredFromCorruption: false,
                recoveryReason: nil
            )
        }

        let data: Data
        do {
            data = try Data(contentsOf: fileURL)
        } catch {
            return quarantineAndReset(reason: "unreadable_file")
        }

        if data.isEmpty {
            return quarantineAndReset(reason: "empty_file")
        }

        let decoder = JSONDecoder()
        guard var decoded = try? decoder.decode(PersistedAppState.self, from: data) else {
            return quarantineAndReset(reason: "corrupt_json")
        }

        guard decoded.schemaVersion == PersistedAppState.currentSchemaVersion else {
            return quarantineAndReset(reason: "unsupported_schema_\(decoded.schemaVersion)")
        }

        decoded = sanitized(decoded)
        return PersistenceLoadResult(
            state: decoded,
            recoveredFromCorruption: false,
            recoveryReason: nil
        )
    }

    public func save(_ state: PersistedAppState) throws {
        var clean = sanitized(state)
        clean.schemaVersion = PersistedAppState.currentSchemaVersion

        let directory = fileURL.deletingLastPathComponent()
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)

        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys]
        let data = try encoder.encode(clean)
        try data.write(to: fileURL, options: [.atomic])
    }

    private func sanitized(_ state: PersistedAppState) -> PersistedAppState {
        var copy = state
        copy.schemaVersion = PersistedAppState.currentSchemaVersion

        let resolvedDeck = DeckThemeCatalog.resolveDeck(id: copy.preferences.selectedDeckId, in: manifest)
        copy.preferences.selectedDeckId = resolvedDeck.id

        if copy.preferences.tabletopSeatCount < 2 || copy.preferences.tabletopSeatCount > 4 {
            copy.preferences.tabletopSeatCount = 4
        }
        if copy.preferences.tabletopTargetScore < 1 {
            copy.preferences.tabletopTargetScore = 10
        }
        if copy.preferences.tabletopPlayerNames.count < 4 {
            let defaults = PersistedPreferences.default.tabletopPlayerNames
            while copy.preferences.tabletopPlayerNames.count < 4 {
                copy.preferences.tabletopPlayerNames.append(defaults[copy.preferences.tabletopPlayerNames.count])
            }
        }
        if let filter = copy.preferences.classicDifficultyFilter, !(1...3).contains(filter) {
            copy.preferences.classicDifficultyFilter = nil
        }

        if copy.history.count > PersistedAppState.maxHistoryRecords {
            copy.history = Array(copy.history.suffix(PersistedAppState.maxHistoryRecords))
        }
        if copy.telemetry.count > PersistedAppState.maxTelemetryRecords {
            copy.telemetry = Array(copy.telemetry.suffix(PersistedAppState.maxTelemetryRecords))
        }
        return copy
    }

    private func quarantineAndReset(reason: String) -> PersistenceLoadResult {
        let backupName = "\(fileURL.lastPathComponent).corrupt-\(Int(Date().timeIntervalSince1970))"
        let backupURL = fileURL.deletingLastPathComponent().appendingPathComponent(backupName)
        try? FileManager.default.moveItem(at: fileURL, to: backupURL)

        let fresh = PersistedAppState.default
        try? save(fresh)
        return PersistenceLoadResult(
            state: fresh,
            recoveredFromCorruption: true,
            recoveryReason: reason
        )
    }
}
