import Better24Engine
import SwiftUI

private enum PadInspectorTab: String, CaseIterable, Identifiable {
    case hintsAndSteps = "Steps & Hints"
    case themes = "Decks & Felt"
    case stats = "Stats & Drift"

    var id: String { rawValue }
}

public struct PadWorkspaceView: View {
    @Bindable public var prefs: AppPreferencesStore
    @Bindable public var soloStore: SoloGameStore
    public var onSelectDestination: ((AppDestination) -> Void)?

    @State private var portraitTab: PadInspectorTab = .hintsAndSteps

    public init(
        prefs: AppPreferencesStore,
        soloStore: SoloGameStore,
        onSelectDestination: ((AppDestination) -> Void)? = nil
    ) {
        self.prefs = prefs
        self.soloStore = soloStore
        self.onSelectDestination = onSelectDestination
    }

    public var body: some View {
        let theme = prefs.activeDeck
        let surfaceStyle = prefs.tableSurfaceStyle

        ZStack {
            theme.surfaceBackgroundColor(style: surfaceStyle)
                .ignoresSafeArea()

            GeometryReader { geo in
                let isLandscapeSplit = geo.size.width > geo.size.height && geo.size.width >= 740

                VStack(spacing: 12) {
                    workspaceTopBar(theme: theme, surfaceStyle: surfaceStyle)
                        .padding(.horizontal, 20)
                        .padding(.top, 10)

                    if isLandscapeSplit {
                        HStack(alignment: .top, spacing: 18) {
                            leftPlayStage(
                                theme: theme,
                                surfaceStyle: surfaceStyle,
                                availableWidth: geo.size.width * 0.55 - 24,
                                availableHeight: geo.size.height - 84,
                                compact: false
                            )
                            .frame(width: geo.size.width * 0.55 - 20)

                            rightInspectorColumn(theme: theme, surfaceStyle: surfaceStyle)
                                .frame(maxWidth: .infinity, maxHeight: .infinity)
                        }
                        .padding(.horizontal, 20)
                        .padding(.bottom, 16)
                    } else {
                        ScrollView {
                            VStack(spacing: 14) {
                                leftPlayStage(
                                    theme: theme,
                                    surfaceStyle: surfaceStyle,
                                    availableWidth: geo.size.width - 36,
                                    availableHeight: max(420, geo.size.height * 0.58),
                                    compact: geo.size.width < 520
                                )

                                portraitInspectorPanel(theme: theme, surfaceStyle: surfaceStyle)
                            }
                            .padding(.horizontal, 18)
                            .padding(.bottom, 18)
                        }
                    }
                }
            }
        }
        .modifier(SoloKeyboardShortcutsModifier(store: soloStore, isEditingText: false))
        .onChange(of: soloStore.hapticPulseCount) { _, _ in PlatformHaptics.lightTap() }
        .onChange(of: soloStore.hapticSuccessCount) { _, _ in PlatformHaptics.success() }
        .onChange(of: soloStore.hapticErrorCount) { _, _ in PlatformHaptics.error() }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("pad_workspace_view")
    }

    private func workspaceTopBar(theme: DeckTheme, surfaceStyle: TableSurfaceStyle) -> some View {
        let ink = theme.chromePrimaryInk(style: surfaceStyle)
        let inkMuted = theme.chromeSecondaryInk(style: surfaceStyle)

        return HStack(spacing: 14) {
            VStack(alignment: .leading, spacing: 2) {
                Text("Better24")
                    .font(.title2.weight(.bold))
                    .foregroundStyle(ink)
                Text("\(theme.name) • \(surfaceStyle.displayName)")
                    .font(.caption)
                    .foregroundStyle(inkMuted)
            }

            Spacer()

            Picker(
                "Workspace Mode",
                selection: Binding(
                    get: { prefs.destination },
                    set: { newDestination in
                        if let onSelectDestination {
                            onSelectDestination(newDestination)
                        } else {
                            prefs.switchDestination(newDestination, soloStore: soloStore, tabletopStore: nil)
                        }
                    }
                )
            ) {
                ForEach(AppDestination.allCases) { dest in
                    Text(dest.displayName).tag(dest)
                }
            }
            .pickerStyle(.segmented)
            .frame(maxWidth: 260)
            .accessibilityIdentifier("destination_picker")

            Button {
                soloStore.startNewSession()
            } label: {
                Label("New Deal", systemImage: "arrow.clockwise")
                    .font(.subheadline.weight(.semibold))
                    .padding(.horizontal, 14)
                    .padding(.vertical, 8)
                    .background(theme.panelBackgroundColor(style: surfaceStyle))
                    .clipShape(Capsule())
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("pad_new_deal_button")
        }
    }

    private func leftPlayStage(
        theme: DeckTheme,
        surfaceStyle: TableSurfaceStyle,
        availableWidth: CGFloat,
        availableHeight: CGFloat,
        compact: Bool
    ) -> some View {
        let cardSize = min(272, max(188, min(availableWidth * 0.56, availableHeight * 0.42)))

        return VStack(spacing: 14) {
            SoloModeControlsView(store: soloStore)

            Divider()

            modeLiveHeader(theme: theme)

            Spacer(minLength: 4)

            if soloStore.isDealing {
                ProgressView("Preparing deck...")
                    .frame(height: cardSize)
            } else if let card = soloStore.currentCard {
                if card.deckType == .classic1to9 {
                    ClassicSquareCardView(card: card, theme: theme, cardSize: cardSize)
                } else {
                    PlayingCardsHandView(
                        card: card,
                        theme: theme,
                        compact: compact,
                        containerWidth: availableWidth - 28
                    )
                }
            } else if soloStore.dailyCompleted {
                VStack(spacing: 10) {
                    Image(systemName: "trophy.fill")
                        .font(.largeTitle)
                        .foregroundStyle(theme.tableAccentColor)
                    Text("Daily 10 Complete! Solved \(soloStore.sessionSolvedCount)/\(soloStore.deckQueue.count)")
                        .font(.headline)
                    Button("Replay Daily 10") {
                        soloStore.startNewSession()
                    }
                    .buttonStyle(.borderedProminent)
                }
                .padding()
            }

            if let banner = soloStore.statusBanner {
                Text(banner.text)
                    .font(.subheadline.weight(.semibold))
                    .foregroundStyle(bannerColor(banner.kind))
                    .multilineTextAlignment(.center)
                    .padding(.horizontal, 12)
                    .padding(.vertical, 6)
                    .background(Color.secondary.opacity(0.1))
                    .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
                    .accessibilityIdentifier("pad_status_banner")
            }

            Spacer(minLength: 4)

            if let reducer = soloStore.reducerState {
                TileMergerTrayView(
                    tiles: reducer.tiles,
                    selectedLeftTileId: soloStore.selectedLeftTileId,
                    selectedOp: soloStore.selectedOp,
                    theme: theme,
                    compact: compact,
                    isDisabled: soloStore.isCardCompleted || soloStore.blitzEnded,
                    identifierPrefix: "solo",
                    onTapTile: { soloStore.tapTile(id: $0) },
                    onTapOp: { soloStore.tapOperator($0) }
                )

                HStack(spacing: 10) {
                    Button {
                        soloStore.undo()
                    } label: {
                        Label("Undo", systemImage: "arrow.uturn.backward")
                            .frame(maxWidth: .infinity)
                    }
                    .buttonStyle(.bordered)
                    .disabled(reducer.history.isEmpty || soloStore.isCardCompleted)
                    .accessibilityIdentifier("solo_undo_button")

                    Button {
                        soloStore.resetTiles()
                    } label: {
                        Label("Reset", systemImage: "arrow.counterclockwise")
                            .frame(maxWidth: .infinity)
                    }
                    .buttonStyle(.bordered)
                    .disabled(reducer.history.isEmpty || soloStore.isCardCompleted)
                    .accessibilityIdentifier("solo_reset_button")

                    Button {
                        soloStore.revealNextHint()
                    } label: {
                        Label("Hint \(soloStore.revealedHintTier)/3", systemImage: "lightbulb")
                            .frame(maxWidth: .infinity)
                    }
                    .buttonStyle(.bordered)
                    .disabled(soloStore.revealedHintTier >= 3 || soloStore.isCardCompleted)
                    .accessibilityIdentifier("solo_hint_button")

                    if (soloStore.mode == .playingCardsA10 || soloStore.mode == .playingCardsAK),
                       !soloStore.guaranteedSolvablePlayingCards {
                        Button {
                            soloStore.claimNoSolution()
                        } label: {
                            Label("No Sol.", systemImage: "nosign")
                                .frame(maxWidth: .infinity)
                        }
                        .buttonStyle(.borderedProminent)
                        .disabled(soloStore.isCardCompleted)
                        .accessibilityIdentifier("solo_no_solution_button")
                    } else {
                        Button {
                            soloStore.skipHand()
                        } label: {
                            Label("Skip", systemImage: "forward.end")
                                .frame(maxWidth: .infinity)
                        }
                        .buttonStyle(.bordered)
                        .disabled(soloStore.isCardCompleted || soloStore.blitzEnded)
                        .accessibilityIdentifier("solo_skip_button")
                    }
                }
            }
        }
        .padding(18)
        .background(theme.panelBackgroundColor(style: surfaceStyle))
        .clipShape(RoundedRectangle(cornerRadius: 20, style: .continuous))
    }

    private func rightInspectorColumn(theme: DeckTheme, surfaceStyle: TableSurfaceStyle) -> some View {
        ScrollView {
            VStack(spacing: 14) {
                inspectorCard(theme: theme, surfaceStyle: surfaceStyle) {
                    VStack(alignment: .leading, spacing: 10) {
                        Text("Live Reduction Steps")
                            .font(.headline)
                        ReductionStepsListView(
                            history: soloStore.reducerState?.history ?? [],
                            theme: theme
                        )
                    }
                }

                inspectorCard(theme: theme, surfaceStyle: surfaceStyle) {
                    hintsSection(theme: theme)
                }

                inspectorCard(theme: theme, surfaceStyle: surfaceStyle) {
                    ThemeAndDeckPickerView(prefs: prefs)
                }

                inspectorCard(theme: theme, surfaceStyle: surfaceStyle) {
                    VStack(alignment: .leading, spacing: 10) {
                        Text("Local Statistics & Empirical Drift")
                            .font(.headline)
                        StatsAndDriftContentView(prefs: prefs)
                    }
                }
            }
        }
    }

    private func portraitInspectorPanel(theme: DeckTheme, surfaceStyle: TableSurfaceStyle) -> some View {
        inspectorCard(theme: theme, surfaceStyle: surfaceStyle) {
            VStack(alignment: .leading, spacing: 12) {
                Picker("Inspector", selection: $portraitTab) {
                    ForEach(PadInspectorTab.allCases) { tab in
                        Text(tab.rawValue).tag(tab)
                    }
                }
                .pickerStyle(.segmented)
                .accessibilityIdentifier("pad_portrait_inspector_picker")

                switch portraitTab {
                case .hintsAndSteps:
                    VStack(alignment: .leading, spacing: 12) {
                        Text("Live Reduction Steps")
                            .font(.headline)
                        ReductionStepsListView(
                            history: soloStore.reducerState?.history ?? [],
                            theme: theme
                        )
                        Divider()
                        hintsSection(theme: theme)
                    }
                case .themes:
                    ThemeAndDeckPickerView(prefs: prefs)
                case .stats:
                    StatsAndDriftContentView(prefs: prefs)
                }
            }
        }
    }

    private func hintsSection(theme: DeckTheme) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text("Tournament Hints")
                    .font(.headline)
                Spacer()
                Button("Reveal Next (\(soloStore.revealedHintTier)/3)") {
                    soloStore.revealNextHint()
                }
                .font(.caption.weight(.semibold))
                .buttonStyle(.bordered)
                .disabled(soloStore.revealedHintTier >= 3 || soloStore.isCardCompleted)
            }

            if soloStore.hintMessages.isEmpty {
                Text("3 tiers: Final operator, First step, and Full preferred solution.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            } else {
                ForEach(Array(soloStore.hintMessages.enumerated()), id: \.offset) { idx, msg in
                    HStack(alignment: .top, spacing: 8) {
                        Text("T\(idx + 1)")
                            .font(.caption2.weight(.bold))
                            .padding(.horizontal, 6)
                            .padding(.vertical, 2)
                            .background(theme.tableAccentColor.opacity(0.25))
                            .clipShape(Capsule())
                        Text(msg)
                            .font(.subheadline.monospaced())
                            .accessibilityIdentifier("solo_hint_message_\(idx)")
                    }
                }
            }
        }
    }

    @ViewBuilder
    private func modeLiveHeader(theme: DeckTheme) -> some View {
        HStack {
            switch soloStore.mode {
            case .blitz3Min:
                Label(formatDuration(soloStore.blitzRemaining), systemImage: "timer")
                    .font(.headline.monospacedDigit())
                    .foregroundStyle(soloStore.blitzEnded ? .red : .primary)
                Spacer()
                Text("Blitz Score: \(soloStore.blitzScore) pts • Solved \(soloStore.sessionSolvedCount)")
                    .font(.subheadline.monospacedDigit().weight(.semibold))
            case .daily10:
                Label("Daily \(soloStore.dailyDateLabel)", systemImage: "calendar")
                    .font(.subheadline.weight(.semibold))
                Spacer()
                Text("Card \(min(soloStore.currentCardIndex + 1, max(1, soloStore.deckQueue.count)))/\(max(1, soloStore.deckQueue.count)) • Solved \(soloStore.sessionSolvedCount)")
                    .font(.subheadline.monospacedDigit().weight(.semibold))
            case .vsBot:
                Text("You \(soloStore.playerVsBotScore) : \(soloStore.botScore) Bot (\(soloStore.botSkill.rawValue.capitalized))")
                    .font(.subheadline.monospacedDigit().weight(.bold))
                Spacer()
                Text(botStatusText)
                    .font(.subheadline.weight(.medium))
                    .foregroundStyle(.secondary)
            default:
                Text(soloStore.mode.fullTitle)
                    .font(.subheadline.weight(.semibold))
                Spacer()
                Text("Session Solved: \(soloStore.sessionSolvedCount)")
                    .font(.subheadline.monospacedDigit().weight(.semibold))
                    .accessibilityIdentifier("solo_session_solved_label")
            }
        }
    }

    private var botStatusText: String {
        switch soloStore.botState {
        case .idle: return "Bot ready"
        case .thinking: return "Bot scanning card..."
        case .claiming: return "Bot solving!"
        case let .solvedCard(expr): return "Bot solved: \(expr)"
        case .passed: return "Bot passed"
        }
    }

    private func inspectorCard<Content: View>(
        theme: DeckTheme,
        surfaceStyle: TableSurfaceStyle,
        @ViewBuilder content: () -> Content
    ) -> some View {
        content()
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(16)
            .background(theme.panelBackgroundColor(style: surfaceStyle))
            .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
    }

    private func bannerColor(_ kind: GameStatusBanner.Kind) -> Color {
        switch kind {
        case .info: return .primary
        case .success: return .green
        case .warning: return .orange
        case .error: return .red
        }
    }

    private func formatDuration(_ duration: Duration) -> String {
        let totalSeconds = max(0, Int(duration.components.seconds))
        let mins = totalSeconds / 60
        let secs = totalSeconds % 60
        return String(format: "%02d:%02d", mins, secs)
    }
}
