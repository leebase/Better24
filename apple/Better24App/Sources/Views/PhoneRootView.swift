import Better24Engine
import SwiftUI

public struct PhoneRootView: View {
    @Bindable public var prefs: AppPreferencesStore
    @Bindable public var soloStore: SoloGameStore

    @State private var showStatsSheet = false
    @State private var showThemeSheet = false

    public init(prefs: AppPreferencesStore, soloStore: SoloGameStore) {
        self.prefs = prefs
        self.soloStore = soloStore
    }

    public var body: some View {
        let theme = prefs.activeDeck
        let surfaceStyle = prefs.tableSurfaceStyle
        let inkPrimary = theme.chromePrimaryInk(style: surfaceStyle)
        let inkSecondary = theme.chromeSecondaryInk(style: surfaceStyle)

        ZStack {
            theme.surfaceBackgroundColor(style: surfaceStyle)
                .ignoresSafeArea()

            GeometryReader { geo in
                let cardSize = min(max(196, geo.size.width - 68), max(196, geo.size.height * 0.33))

                VStack(spacing: 10) {
                    // Top bar
                    HStack(spacing: 10) {
                        VStack(alignment: .leading, spacing: 1) {
                            Text("Better24")
                                .font(.headline.weight(.bold))
                                .foregroundStyle(inkPrimary)
                            Text(theme.name)
                                .font(.caption2)
                                .foregroundStyle(inkSecondary)
                        }
                        Spacer()
                        Button {
                            showThemeSheet = true
                        } label: {
                            Image(systemName: "paintbrush.fill")
                                .font(.body)
                                .padding(8)
                                .background(theme.panelBackgroundColor(style: surfaceStyle))
                                .clipShape(Circle())
                        }
                        .accessibilityIdentifier("phone_theme_button")
                        .accessibilityLabel("Decks and Surface")

                        Button {
                            showStatsSheet = true
                        } label: {
                            Image(systemName: "chart.bar.fill")
                                .font(.body)
                                .padding(8)
                                .background(theme.panelBackgroundColor(style: surfaceStyle))
                                .clipShape(Circle())
                        }
                        .accessibilityIdentifier("phone_stats_button")
                        .accessibilityLabel("Local Stats and History")

                        Button {
                            soloStore.startNewSession()
                        } label: {
                            Image(systemName: "arrow.clockwise")
                                .font(.body.weight(.semibold))
                                .padding(8)
                                .background(theme.panelBackgroundColor(style: surfaceStyle))
                                .clipShape(Circle())
                        }
                        .accessibilityIdentifier("phone_new_deal_button")
                        .accessibilityLabel("New Deal")
                    }
                    .padding(.horizontal, 16)
                    .padding(.top, 4)

                    // Mode & sub-option selector
                    SoloModeControlsView(store: soloStore)
                        .padding(.horizontal, 16)
                        .padding(.vertical, 6)
                        .background(theme.panelBackgroundColor(style: surfaceStyle).opacity(0.9))
                        .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                        .padding(.horizontal, 16)

                    // Live mode telemetry badge
                    modeHeaderStrip(theme: theme, surfaceStyle: surfaceStyle)
                        .padding(.horizontal, 16)

                    Spacer(minLength: 4)

                    // Card stage
                    if soloStore.isDealing {
                        ProgressView("Preparing deck...")
                            .tint(inkPrimary)
                            .foregroundStyle(inkPrimary)
                    } else if let card = soloStore.currentCard {
                        if card.deckType == .classic1to9 {
                            ClassicSquareCardView(card: card, theme: theme, cardSize: cardSize)
                        } else {
                            PlayingCardsHandView(
                                card: card,
                                theme: theme,
                                compact: true,
                                containerWidth: geo.size.width - 32
                            )
                        }
                    } else if soloStore.dailyCompleted {
                        dailyCompleteCard(theme: theme, surfaceStyle: surfaceStyle)
                    }

                    // Hint / status banner
                    if let lastHint = soloStore.hintMessages.last {
                        Text(lastHint)
                            .font(.caption.weight(.medium))
                            .foregroundStyle(theme.inkPrimaryColor)
                            .multilineTextAlignment(.center)
                            .padding(.horizontal, 12)
                            .padding(.vertical, 6)
                            .background(theme.tileDerivedBgColor.opacity(0.95))
                            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
                            .padding(.horizontal, 16)
                            .accessibilityIdentifier("phone_hint_banner")
                    }

                    if let banner = soloStore.statusBanner {
                        Text(banner.text)
                            .font(.caption.weight(.semibold))
                            .foregroundStyle(bannerColor(banner.kind))
                            .multilineTextAlignment(.center)
                            .padding(.horizontal, 12)
                            .padding(.vertical, 6)
                            .background(theme.panelBackgroundColor(style: surfaceStyle))
                            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
                            .padding(.horizontal, 16)
                            .accessibilityIdentifier("phone_status_banner")
                    }

                    Spacer(minLength: 4)

                    // Thumb-friendly bottom controls
                    if let reducer = soloStore.reducerState {
                        VStack(spacing: 10) {
                            TileMergerTrayView(
                                tiles: reducer.tiles,
                                selectedLeftTileId: soloStore.selectedLeftTileId,
                                selectedOp: soloStore.selectedOp,
                                theme: theme,
                                compact: true,
                                isDisabled: soloStore.isCardCompleted || soloStore.blitzEnded,
                                identifierPrefix: "solo",
                                onTapTile: { soloStore.tapTile(id: $0) },
                                onTapOp: { soloStore.tapOperator($0) }
                            )

                            HStack(spacing: 8) {
                                compactActionButton("Undo", systemImage: "arrow.uturn.backward", id: "solo_undo_button") {
                                    soloStore.undo()
                                }
                                .disabled(reducer.history.isEmpty || soloStore.isCardCompleted)

                                compactActionButton("Reset", systemImage: "arrow.counterclockwise", id: "solo_reset_button") {
                                    soloStore.resetTiles()
                                }
                                .disabled(reducer.history.isEmpty || soloStore.isCardCompleted)

                                compactActionButton(
                                    "Hint \(soloStore.revealedHintTier)/3",
                                    systemImage: "lightbulb",
                                    id: "solo_hint_button"
                                ) {
                                    soloStore.revealNextHint()
                                }
                                .disabled(soloStore.revealedHintTier >= 3 || soloStore.isCardCompleted)

                                if (soloStore.mode == .playingCardsA10 || soloStore.mode == .playingCardsAK),
                                   !soloStore.guaranteedSolvablePlayingCards {
                                    compactActionButton("No Sol.", systemImage: "nosign", id: "solo_no_solution_button") {
                                        soloStore.claimNoSolution()
                                    }
                                    .disabled(soloStore.isCardCompleted)
                                } else {
                                    compactActionButton("Skip", systemImage: "forward.end", id: "solo_skip_button") {
                                        soloStore.skipHand()
                                    }
                                    .disabled(soloStore.isCardCompleted || soloStore.blitzEnded)
                                }
                            }
                        }
                        .padding(12)
                        .background(theme.panelBackgroundColor(style: surfaceStyle))
                        .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
                        .padding(.horizontal, 14)
                        .padding(.bottom, 8)
                    }
                }
            }
        }
        .sheet(isPresented: $showStatsSheet) {
            StatsSheetView(prefs: prefs)
        }
        .sheet(isPresented: $showThemeSheet) {
            ThemeSettingsSheetView(prefs: prefs)
        }
        .onChange(of: soloStore.hapticPulseCount) { _, _ in PlatformHaptics.lightTap() }
        .onChange(of: soloStore.hapticSuccessCount) { _, _ in PlatformHaptics.success() }
        .onChange(of: soloStore.hapticErrorCount) { _, _ in PlatformHaptics.error() }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("phone_root_view")
    }

    @ViewBuilder
    private func modeHeaderStrip(theme: DeckTheme, surfaceStyle: TableSurfaceStyle) -> some View {
        let ink = theme.chromePrimaryInk(style: surfaceStyle)
        HStack(spacing: 12) {
            switch soloStore.mode {
            case .blitz3Min:
                Label(formatDuration(soloStore.blitzRemaining), systemImage: "timer")
                    .font(.subheadline.monospacedDigit().weight(.bold))
                    .foregroundStyle(soloStore.blitzEnded ? .red : ink)
                Spacer()
                Text("Score: \(soloStore.blitzScore) pts")
                    .font(.subheadline.monospacedDigit().weight(.semibold))
                    .foregroundStyle(ink)
            case .daily10:
                Label("Daily \(soloStore.dailyDateLabel)", systemImage: "calendar")
                    .font(.caption.weight(.semibold))
                    .foregroundStyle(ink)
                Spacer()
                Text("Card \(min(soloStore.currentCardIndex + 1, max(1, soloStore.deckQueue.count)))/\(max(1, soloStore.deckQueue.count)) • Solved \(soloStore.sessionSolvedCount)")
                    .font(.caption.monospacedDigit().weight(.semibold))
                    .foregroundStyle(ink)
            case .vsBot:
                Text("You \(soloStore.playerVsBotScore) : \(soloStore.botScore) Bot (\(soloStore.botSkill.rawValue.capitalized))")
                    .font(.caption.monospacedDigit().weight(.bold))
                    .foregroundStyle(ink)
                Spacer()
                Text(botStatusLabel(soloStore.botState))
                    .font(.caption.weight(.medium))
                    .foregroundStyle(theme.chromeSecondaryInk(style: surfaceStyle))
            default:
                Text(soloStore.mode.fullTitle)
                    .font(.caption.weight(.semibold))
                    .foregroundStyle(ink)
                Spacer()
                Text("Solved: \(soloStore.sessionSolvedCount)")
                    .font(.caption.monospacedDigit().weight(.semibold))
                    .foregroundStyle(ink)
                    .accessibilityIdentifier("solo_session_solved_label")
            }
        }
        .padding(.horizontal, 12)
    }

    private func dailyCompleteCard(theme: DeckTheme, surfaceStyle: TableSurfaceStyle) -> some View {
        VStack(spacing: 12) {
            Image(systemName: "trophy.fill")
                .font(.largeTitle)
                .foregroundStyle(theme.tableAccentColor)
            Text("Daily 10 Complete!")
                .font(.title3.weight(.bold))
            Text("Solved \(soloStore.sessionSolvedCount) of \(soloStore.deckQueue.count) cards.")
                .font(.subheadline)
            Button("Play Again") {
                soloStore.startNewSession()
            }
            .buttonStyle(.borderedProminent)
        }
        .padding(24)
        .background(theme.panelBackgroundColor(style: surfaceStyle))
        .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
    }

    private func compactActionButton(
        _ title: String,
        systemImage: String,
        id: String,
        action: @escaping () -> Void
    ) -> some View {
        Button(action: action) {
            VStack(spacing: 2) {
                Image(systemName: systemImage)
                    .font(.caption.weight(.semibold))
                Text(title)
                    .font(.caption2.weight(.semibold))
                    .lineLimit(1)
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 7)
            .background(Color.secondary.opacity(0.14))
            .clipShape(RoundedRectangle(cornerRadius: 9, style: .continuous))
        }
        .buttonStyle(.plain)
        .accessibilityIdentifier(id)
    }

    private func botStatusLabel(_ state: BotTurnState) -> String {
        switch state {
        case .idle: return "Ready"
        case .thinking: return "Bot scanning..."
        case .claiming: return "Bot solving!"
        case .solvedCard: return "Bot scored"
        case .passed: return "Bot passed"
        }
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
