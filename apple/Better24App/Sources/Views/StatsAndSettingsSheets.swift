import Better24Engine
import SwiftUI

public struct ThemeAndDeckPickerView: View {
    @Bindable public var prefs: AppPreferencesStore

    public init(prefs: AppPreferencesStore) {
        self.prefs = prefs
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Card Deck Artwork")
                .font(.headline)

            LazyVGrid(columns: [GridItem(.flexible()), GridItem(.flexible())], spacing: 10) {
                ForEach(prefs.manifest.decks) { deck in
                    let isSelected = prefs.activeDeck.id == deck.id
                    Button {
                        prefs.selectDeck(id: deck.id)
                    } label: {
                        HStack(spacing: 10) {
                            DeckPreviewThumbnail(deck: deck, isSelected: isSelected)
                            VStack(alignment: .leading, spacing: 2) {
                                Text(deck.name)
                                    .font(.subheadline.weight(.semibold))
                                    .lineLimit(1)
                                Text(deck.isDark ? "Dark Deco" : "Light")
                                    .font(.caption2)
                                    .foregroundStyle(.secondary)
                            }
                            Spacer(minLength: 0)
                        }
                        .padding(8)
                        .background(
                            RoundedRectangle(cornerRadius: 10, style: .continuous)
                                .fill(isSelected ? Color.accentColor.opacity(0.14) : Color.secondary.opacity(0.08))
                        )
                        .overlay(
                            RoundedRectangle(cornerRadius: 10, style: .continuous)
                                .strokeBorder(isSelected ? Color.accentColor : Color.clear, lineWidth: 1.5)
                        )
                    }
                    .buttonStyle(.plain)
                    .accessibilityIdentifier("deck_option_\(deck.id)")
                }
            }

            Divider()

            Picker("Table Surface", selection: $prefs.tableSurfaceStyle) {
                ForEach(TableSurfaceStyle.allCases) { style in
                    Text(style.displayName).tag(style)
                }
            }
            .pickerStyle(.segmented)
            .accessibilityIdentifier("table_surface_picker")
        }
    }
}

public struct StatsAndDriftContentView: View {
    public let prefs: AppPreferencesStore

    public init(prefs: AppPreferencesStore) {
        self.prefs = prefs
    }

    public var body: some View {
        let summary = prefs.telemetrySummary
        let totalAttempts = prefs.history.count
        let solvedCount = prefs.history.filter(\.solved).count

        VStack(alignment: .leading, spacing: 14) {
            HStack(spacing: 12) {
                StatPill(label: "Hands", value: "\(totalAttempts)")
                StatPill(label: "Solved", value: "\(solvedCount)")
                StatPill(
                    label: "Win Rate",
                    value: totalAttempts == 0 ? "—" : "\(Int((Double(solvedCount) / Double(totalAttempts)) * 100))%"
                )
            }

            if let summary, !summary.tiers.isEmpty {
                VStack(alignment: .leading, spacing: 6) {
                    Text("Tier Benchmarks")
                        .font(.subheadline.weight(.semibold))
                    ForEach(summary.tiers.indices, id: \.self) { idx in
                        let tier = summary.tiers[idx]
                        HStack {
                            Text("\(deckLabel(tier.deckType)) • \(tier.mathDots)♦")
                                .font(.caption.weight(.medium))
                            Spacer()
                            Text("\(tier.solveRate.solved)/\(tier.solveRate.attempts)")
                                .font(.caption.monospacedDigit())
                                .foregroundStyle(.secondary)
                            Text(tier.medianSolveMs.map { formatMs($0) } ?? "—")
                                .font(.caption.monospacedDigit().weight(.semibold))
                        }
                    }
                }
            }

            let driftedHands = (summary?.hands ?? []).filter { $0.drift != .insufficientData }
            if !driftedHands.isEmpty {
                VStack(alignment: .leading, spacing: 6) {
                    Text("Empirical Difficulty Drift")
                        .font(.subheadline.weight(.semibold))
                    ForEach(driftedHands.prefix(8).indices, id: \.self) { idx in
                        let h = driftedHands[idx]
                        HStack {
                            Text("[\(h.handKey)]")
                                .font(.caption.monospaced())
                            Spacer()
                            Text(driftLabel(h.drift))
                                .font(.caption2.weight(.semibold))
                                .padding(.horizontal, 6)
                                .padding(.vertical, 2)
                                .background(driftColor(h.drift).opacity(0.16))
                                .foregroundStyle(driftColor(h.drift))
                                .clipShape(Capsule())
                        }
                    }
                }
            }

            if !prefs.history.isEmpty {
                VStack(alignment: .leading, spacing: 6) {
                    Text("Recent Hands")
                        .font(.subheadline.weight(.semibold))
                    ForEach(prefs.history.suffix(12).reversed()) { rec in
                        HStack {
                            Image(systemName: rec.solved ? "checkmark.circle.fill" : "xmark.circle")
                                .foregroundStyle(rec.solved ? .green : .orange)
                            VStack(alignment: .leading, spacing: 1) {
                                Text("[\(rec.handKey)] • \(rec.expression ?? rec.mode)")
                                    .font(.caption.monospaced())
                                    .lineLimit(1)
                                if let winner = rec.winnerLabel {
                                    Text("Winner: \(winner)")
                                        .font(.caption2)
                                        .foregroundStyle(.secondary)
                                }
                            }
                            Spacer()
                            Text(formatMs(rec.solveMs))
                                .font(.caption2.monospacedDigit())
                                .foregroundStyle(.secondary)
                        }
                    }
                }
            } else {
                Text("Solve a few hands offline to populate tier medians and empirical drift analytics.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
        }
    }

    private func deckLabel(_ deck: DeckType) -> String {
        switch deck {
        case .classic1to9: return "Classic"
        case .playingCardsA10: return "A–10"
        case .playingCardsAK: return "A–K"
        }
    }

    private func driftLabel(_ drift: DriftClassification) -> String {
        switch drift {
        case .easierThanMath: return "Easier than math"
        case .harderThanMath: return "Harder than math"
        case .matches: return "Matches math"
        case .insufficientData: return "Need ≥5"
        }
    }

    private func driftColor(_ drift: DriftClassification) -> Color {
        switch drift {
        case .easierThanMath: return .green
        case .harderThanMath: return .red
        case .matches: return .blue
        case .insufficientData: return .secondary
        }
    }

    private func formatMs(_ ms: Int) -> String {
        if ms < 1000 { return "\(ms)ms" }
        return String(format: "%.1fs", Double(ms) / 1000.0)
    }
}

private struct StatPill: View {
    let label: String
    let value: String

    var body: some View {
        VStack(spacing: 2) {
            Text(value)
                .font(.headline.monospacedDigit())
            Text(label)
                .font(.caption2)
                .foregroundStyle(.secondary)
        }
        .frame(maxWidth: .infinity)
        .padding(.vertical, 8)
        .background(Color.secondary.opacity(0.1))
        .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
    }
}

public struct StatsSheetView: View {
    @Environment(\.dismiss) private var dismiss
    public let prefs: AppPreferencesStore

    public init(prefs: AppPreferencesStore) {
        self.prefs = prefs
    }

    public var body: some View {
        NavigationStack {
            ScrollView {
                StatsAndDriftContentView(prefs: prefs)
                    .padding()
            }
            .navigationTitle("Local Stats & History")
            #if os(iOS)
            .navigationBarTitleDisplayMode(.inline)
            #endif
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("Done") { dismiss() }
                }
            }
        }
    }
}

public struct ThemeSettingsSheetView: View {
    @Environment(\.dismiss) private var dismiss
    @Bindable public var prefs: AppPreferencesStore

    public init(prefs: AppPreferencesStore) {
        self.prefs = prefs
    }

    public var body: some View {
        NavigationStack {
            ScrollView {
                ThemeAndDeckPickerView(prefs: prefs)
                    .padding()
            }
            .navigationTitle("Decks & Surface")
            #if os(iOS)
            .navigationBarTitleDisplayMode(.inline)
            #endif
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("Done") { dismiss() }
                }
            }
        }
    }
}

public struct SoloModeControlsView: View {
    @Bindable public var store: SoloGameStore

    public init(store: SoloGameStore) {
        self.store = store
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            ScrollView(.horizontal, showsIndicators: false) {
                HStack(spacing: 8) {
                    ForEach(SoloGameMode.allCases) { mode in
                        let isSelected = store.mode == mode
                        Button {
                            store.switchMode(mode)
                        } label: {
                            Text(mode.shortTitle)
                                .font(.caption.weight(.semibold))
                                .padding(.horizontal, 12)
                                .padding(.vertical, 7)
                                .background(isSelected ? Color.accentColor : Color.secondary.opacity(0.16))
                                .foregroundStyle(isSelected ? Color.white : Color.primary)
                                .clipShape(Capsule())
                        }
                        .buttonStyle(.plain)
                        .accessibilityIdentifier("mode_pill_\(mode.rawValue)")
                    }
                }
            }

            if store.mode == .classic1to9 {
                HStack(spacing: 6) {
                    Text("Filter:")
                        .font(.caption.weight(.medium))
                        .foregroundStyle(.secondary)
                    filterChip(title: "All", filter: .all, id: "filter_all")
                    filterChip(title: "1♦ Easy", filter: .dots(1), id: "filter_1")
                    filterChip(title: "2♦ Med", filter: .dots(2), id: "filter_2")
                    filterChip(title: "3♦ Hard", filter: .dots(3), id: "filter_3")
                }
            } else if store.mode == .playingCardsA10 || store.mode == .playingCardsAK {
                Toggle(
                    "Guaranteed Solvable Only",
                    isOn: Binding(
                        get: { store.guaranteedSolvablePlayingCards },
                        set: { store.setGuaranteedSolvable($0) }
                    )
                )
                .font(.caption.weight(.medium))
                .accessibilityIdentifier("guaranteed_solvable_toggle")
            } else if store.mode == .vsBot {
                HStack(spacing: 6) {
                    Text("Bot:")
                        .font(.caption.weight(.medium))
                        .foregroundStyle(.secondary)
                    ForEach(BotSkillLevel.allCases, id: \.rawValue) { skill in
                        let active = store.botSkill == skill
                        Button(skill.rawValue.capitalized) {
                            store.setBotSkill(skill)
                        }
                        .font(.caption2.weight(.semibold))
                        .padding(.horizontal, 9)
                        .padding(.vertical, 5)
                        .background(active ? Color.accentColor : Color.secondary.opacity(0.16))
                        .foregroundStyle(active ? .white : .primary)
                        .clipShape(Capsule())
                        .buttonStyle(.plain)
                        .accessibilityIdentifier("bot_skill_\(skill.rawValue)")
                    }
                }
            }
        }
    }

    private func filterChip(title: String, filter: ClassicDifficultyFilter, id: String) -> some View {
        let active = store.classicFilter == filter
        return Button(title) {
            store.setClassicFilter(filter)
        }
        .font(.caption2.weight(.semibold))
        .padding(.horizontal, 9)
        .padding(.vertical, 5)
        .background(active ? Color.accentColor : Color.secondary.opacity(0.16))
        .foregroundStyle(active ? .white : .primary)
        .clipShape(Capsule())
        .buttonStyle(.plain)
        .accessibilityIdentifier(id)
    }
}
