import Better24Engine
import SwiftUI

private struct RotatedEdgeContainer<Content: View>: View {
    let edge: TabletopSeatEdge
    let unrotatedSize: CGSize
    @ViewBuilder let content: () -> Content

    private var isVerticalSide: Bool {
        edge == .left || edge == .right
    }

    var body: some View {
        content()
            .frame(width: unrotatedSize.width, height: unrotatedSize.height)
            .rotationEffect(edge.rotationAngle)
            .frame(
                width: isVerticalSide ? unrotatedSize.height : unrotatedSize.width,
                height: isVerticalSide ? unrotatedSize.width : unrotatedSize.height
            )
            .contentShape(Rectangle())
    }
}

public struct PadTabletopView: View {
    @Bindable public var prefs: AppPreferencesStore
    @Bindable public var store: TabletopStore
    public var onSelectDestination: ((AppDestination) -> Void)?

    @State private var showSetupSheet = false
    @State private var isEditingText = false

    public init(
        prefs: AppPreferencesStore,
        store: TabletopStore,
        onSelectDestination: ((AppDestination) -> Void)? = nil
    ) {
        self.prefs = prefs
        self.store = store
        self.onSelectDestination = onSelectDestination
    }

    public var body: some View {
        let theme = prefs.activeDeck
        let surfaceStyle = prefs.tableSurfaceStyle

        ZStack {
            theme.surfaceBackgroundColor(style: surfaceStyle)
                .ignoresSafeArea()

            // Felt / tabletop subtle border ring
            RoundedRectangle(cornerRadius: 28, style: .continuous)
                .strokeBorder(theme.tableAccentColor.opacity(0.32), lineWidth: 2)
                .padding(10)
                .ignoresSafeArea()

            GeometryReader { geo in
                let minSide = min(geo.size.width, geo.size.height)
                let stationWidth = min(310, max(210, minSide * 0.42))
                let stationHeight: CGFloat = 86
                let centralCardSize = min(230, max(150, minSide * 0.31))

                ZStack {
                    // Edge-mounted rotated player stations
                    ForEach(store.seats) { seat in
                        seatStationWrapper(
                            seat: seat,
                            theme: theme,
                            surfaceStyle: surfaceStyle,
                            unrotatedSize: CGSize(width: stationWidth, height: stationHeight),
                            containerSize: geo.size
                        )
                    }

                    // Corner HUD controls (clear of all 4 cardinal player edges)
                    VStack {
                        HStack {
                            cornerControlsLeft(theme: theme, surfaceStyle: surfaceStyle)
                            Spacer()
                            cornerControlsRight(theme: theme, surfaceStyle: surfaceStyle)
                        }
                        Spacer()
                    }
                    .padding(16)

                    // Center stage: Card, Active Rotated Solver Pad, or Round Outcome
                    centerStage(
                        theme: theme,
                        surfaceStyle: surfaceStyle,
                        centralCardSize: centralCardSize,
                        minSide: minSide
                    )
                }
            }
        }
        .modifier(TabletopKeyboardShortcutsModifier(store: store, isEditingText: isEditingText || showSetupSheet))
        .onChange(of: store.hapticPulseCount) { _, _ in PlatformHaptics.lightTap() }
        .onChange(of: store.hapticSuccessCount) { _, _ in PlatformHaptics.success() }
        .onChange(of: store.hapticErrorCount) { _, _ in PlatformHaptics.error() }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("pad_tabletop_view")
    }

    private func cornerControlsLeft(theme: DeckTheme, surfaceStyle: TableSurfaceStyle) -> some View {
        HStack(spacing: 8) {
            Button {
                if let onSelectDestination {
                    onSelectDestination(.solo)
                } else {
                    prefs.switchDestination(.solo, soloStore: nil, tabletopStore: store)
                }
            } label: {
                Label("Solo", systemImage: "chevron.left")
                    .font(.caption.weight(.semibold))
                    .padding(.horizontal, 10)
                    .padding(.vertical, 7)
                    .background(theme.panelBackgroundColor(style: surfaceStyle))
                    .clipShape(Capsule())
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("tabletop_exit_solo_button")

            Button {
                showSetupSheet = true
            } label: {
                Label("\(store.seatCount)P • \(store.targetScore)pts", systemImage: "slider.horizontal.3")
                    .font(.caption.weight(.semibold))
                    .padding(.horizontal, 10)
                    .padding(.vertical, 7)
                    .background(theme.panelBackgroundColor(style: surfaceStyle))
                    .clipShape(Capsule())
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("tabletop_setup_button")
            .popover(isPresented: $showSetupSheet, arrowEdge: .top) {
                TabletopSetupSheet(prefs: prefs, store: store, isEditingText: $isEditingText)
                    .onDisappear { isEditingText = false }
            }
        }
    }

    private func cornerControlsRight(theme: DeckTheme, surfaceStyle: TableSurfaceStyle) -> some View {
        HStack(spacing: 8) {
            Menu {
                ForEach(prefs.manifest.decks) { deck in
                    Button(deck.name) {
                        prefs.selectDeck(id: deck.id)
                    }
                }
            } label: {
                Label(theme.name, systemImage: "paintbrush")
                    .font(.caption.weight(.semibold))
                    .padding(.horizontal, 10)
                    .padding(.vertical, 7)
                    .background(theme.panelBackgroundColor(style: surfaceStyle))
                    .clipShape(Capsule())
            }
            .accessibilityIdentifier("tabletop_deck_menu")

            Button {
                store.rematch()
            } label: {
                Label("Rematch", systemImage: "arrow.clockwise")
                    .font(.caption.weight(.semibold))
                    .padding(.horizontal, 10)
                    .padding(.vertical, 7)
                    .background(theme.panelBackgroundColor(style: surfaceStyle))
                    .clipShape(Capsule())
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("tabletop_rematch_button")
        }
    }

    @ViewBuilder
    private func seatStationWrapper(
        seat: TabletopSeat,
        theme: DeckTheme,
        surfaceStyle: TableSurfaceStyle,
        unrotatedSize: CGSize,
        containerSize: CGSize
    ) -> some View {
        let station = RotatedEdgeContainer(edge: seat.edge, unrotatedSize: unrotatedSize) {
            seatStationCard(seat: seat, theme: theme, surfaceStyle: surfaceStyle)
        }

        switch seat.edge {
        case .bottom:
            VStack {
                Spacer()
                station.padding(.bottom, 14)
            }
        case .top:
            VStack {
                station.padding(.top, 14)
                Spacer()
            }
        case .left:
            HStack {
                station.padding(.leading, 14)
                Spacer()
            }
        case .right:
            HStack {
                Spacer()
                station.padding(.trailing, 14)
            }
        }
    }

    private func seatStationCard(
        seat: TabletopSeat,
        theme: DeckTheme,
        surfaceStyle: TableSurfaceStyle
    ) -> some View {
        let isClaimedByMe: Bool = {
            if case let .claimed(seatId) = store.phase { return seatId == seat.id }
            return false
        }()
        let canClaim: Bool = {
            if case .openForClaims = store.phase { return !seat.isLockedOutForCurrentCard }
            return false
        }()

        return HStack(spacing: 10) {
            VStack(alignment: .leading, spacing: 2) {
                HStack(spacing: 6) {
                    Text(seat.name)
                        .font(.subheadline.weight(.bold))
                        .foregroundStyle(theme.inkPrimaryColor)
                        .lineLimit(1)
                    Text("[\(seat.edge.buzzerKey)]")
                        .font(.caption2.monospaced().weight(.semibold))
                        .foregroundStyle(theme.inkMutedColor)
                }
                Text("Score: \(seat.score) / \(store.targetScore)")
                    .font(.caption.monospacedDigit().weight(.semibold))
                    .foregroundStyle(theme.inkMutedColor)
            }

            Spacer(minLength: 4)

            if seat.isLockedOutForCurrentCard {
                Text("Locked")
                    .font(.caption.weight(.bold))
                    .padding(.horizontal, 12)
                    .padding(.vertical, 8)
                    .background(Color.red.opacity(0.16))
                    .foregroundStyle(.red)
                    .clipShape(Capsule())
                    .accessibilityIdentifier("tabletop_locked_seat_\(seat.id)")
            } else if isClaimedByMe {
                Text("Solving")
                    .font(.caption.weight(.bold))
                    .padding(.horizontal, 12)
                    .padding(.vertical, 8)
                    .background(theme.tableAccentColor)
                    .foregroundStyle(theme.cardBgColor)
                    .clipShape(Capsule())
            } else {
                Button {
                    store.claim(seatId: seat.id)
                } label: {
                    Text("Claim")
                        .font(.subheadline.weight(.bold))
                        .padding(.horizontal, 18)
                        .padding(.vertical, 10)
                        .background(canClaim ? theme.tableAccentColor : Color.secondary.opacity(0.25))
                        .foregroundStyle(canClaim ? theme.cardBgColor : Color.secondary)
                        .clipShape(Capsule())
                }
                .buttonStyle(.plain)
                .disabled(!canClaim)
                .accessibilityIdentifier("tabletop_claim_seat_\(seat.id)")
                .accessibilityLabel("Claim for \(seat.name)")
            }
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 10)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(theme.cardBgColor.opacity(0.96))
        .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 16, style: .continuous)
                .strokeBorder(
                    isClaimedByMe ? theme.tableAccentColor : theme.cardBorderColor,
                    lineWidth: isClaimedByMe ? 3 : 1.5
                )
        )
        .shadow(color: Color.black.opacity(0.18), radius: 8, y: 3)
    }

    @ViewBuilder
    private func centerStage(
        theme: DeckTheme,
        surfaceStyle: TableSurfaceStyle,
        centralCardSize: CGFloat,
        minSide: CGFloat
    ) -> some View {
        switch store.phase {
        case .dealing:
            ProgressView("Dealing Tabletop Deck...")
                .padding(20)
                .background(theme.panelBackgroundColor(style: surfaceStyle))
                .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))

        case .openForClaims:
            if let card = store.currentCard {
                VStack(spacing: 10) {
                    if card.deckType == .classic1to9 {
                        ClassicSquareCardView(card: card, theme: theme, cardSize: centralCardSize)
                    } else {
                        PlayingCardsHandView(
                            card: card,
                            theme: theme,
                            compact: true,
                            containerWidth: max(240, centralCardSize * 1.45)
                        )
                    }
                    Text("Tap Claim or press Z / Q / P / M")
                        .font(.caption.weight(.semibold))
                        .foregroundStyle(theme.chromePrimaryInk(style: surfaceStyle))
                        .padding(.horizontal, 12)
                        .padding(.vertical, 5)
                        .background(theme.panelBackgroundColor(style: surfaceStyle).opacity(0.9))
                        .clipShape(Capsule())
                }
            }

        case let .claimed(seatId):
            if let seat = store.seats.first(where: { $0.id == seatId }),
               let reducer = store.activeReducerState {
                let padWidth = min(352, max(284, minSide * 0.56))
                let padHeight: CGFloat = 236

                RotatedEdgeContainer(
                    edge: seat.edge,
                    unrotatedSize: CGSize(width: padWidth, height: padHeight)
                ) {
                    activeSolverPad(
                        seat: seat,
                        reducer: reducer,
                        theme: theme,
                        surfaceStyle: surfaceStyle
                    )
                }
            }

        case let .roundSolved(winnerSeatId, expr, pointsAwarded):
            let winnerName = store.seats.first(where: { $0.id == winnerSeatId })?.name ?? "Player"
            roundSummaryModal(
                title: "\(winnerName) Solved It!",
                subtitle: "\(expr) = 24  (+\(pointsAwarded) pts)",
                buttonTitle: "Next Card",
                buttonId: "tabletop_next_round_button",
                theme: theme,
                surfaceStyle: surfaceStyle
            ) {
                store.nextRound()
            }

        case let .allForfeited(solutionExpr):
            roundSummaryModal(
                title: "All Players Locked Out",
                subtitle: solutionExpr.map { "Solution: \($0) = 24" } ?? "No player solved this card.",
                buttonTitle: "Next Card",
                buttonId: "tabletop_next_round_button",
                theme: theme,
                surfaceStyle: surfaceStyle
            ) {
                store.nextRound()
            }

        case let .matchFinished(winnerSeatIds):
            let names = store.seats
                .filter { winnerSeatIds.contains($0.id) }
                .map(\.name)
                .joined(separator: " & ")
            roundSummaryModal(
                title: "Match Winner: \(names)",
                subtitle: store.seats.map { "\($0.name): \($0.score)" }.joined(separator: "  •  "),
                buttonTitle: "Rematch",
                buttonId: "tabletop_winner_rematch_button",
                theme: theme,
                surfaceStyle: surfaceStyle
            ) {
                store.rematch()
            }
        }
    }

    private func activeSolverPad(
        seat: TabletopSeat,
        reducer: ReducerState,
        theme: DeckTheme,
        surfaceStyle: TableSurfaceStyle
    ) -> some View {
        let secs = max(0, Int(ceil(Double(store.shotClockRemaining.components.seconds) + Double(store.shotClockRemaining.components.attoseconds) / 1e18)))

        return VStack(spacing: 10) {
            HStack {
                Text("\(seat.name)'s Turn")
                    .font(.subheadline.weight(.bold))
                    .foregroundStyle(theme.inkPrimaryColor)
                Spacer()
                Label("\(secs)s", systemImage: "timer")
                    .font(.subheadline.monospacedDigit().weight(.bold))
                    .foregroundStyle(secs <= 5 ? .red : theme.inkPrimaryColor)
                    .accessibilityIdentifier("tabletop_shot_clock")
            }

            if let err = store.activeClaimErrorText {
                Text(err)
                    .font(.caption.weight(.semibold))
                    .foregroundStyle(.orange)
                    .lineLimit(1)
            }

            TileMergerTrayView(
                tiles: reducer.tiles,
                selectedLeftTileId: store.selectedLeftTileId,
                selectedOp: store.selectedOp,
                theme: theme,
                compact: true,
                isDisabled: false,
                identifierPrefix: "tabletop_active",
                onTapTile: { store.tapTile(id: $0) },
                onTapOp: { store.tapOperator($0) }
            )

            HStack(spacing: 8) {
                Button("Undo") {
                    store.undo()
                }
                .font(.caption.weight(.semibold))
                .buttonStyle(.bordered)
                .disabled(reducer.history.isEmpty)
                .accessibilityIdentifier("tabletop_active_undo")

                Button("Reset") {
                    store.resetTiles()
                }
                .font(.caption.weight(.semibold))
                .buttonStyle(.bordered)
                .disabled(reducer.history.isEmpty)
                .accessibilityIdentifier("tabletop_active_reset")

                Spacer()

                Button("Forfeit") {
                    store.forfeitActiveClaim()
                }
                .font(.caption.weight(.bold))
                .buttonStyle(.borderedProminent)
                .tint(.red)
                .accessibilityIdentifier("tabletop_active_forfeit")
            }
        }
        .padding(14)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(theme.cardBgColor)
        .clipShape(RoundedRectangle(cornerRadius: 20, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 20, style: .continuous)
                .strokeBorder(theme.tableAccentColor, lineWidth: 3)
        )
        .shadow(color: Color.black.opacity(0.28), radius: 16, y: 6)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("tabletop_active_pad")
    }

    private func roundSummaryModal(
        title: String,
        subtitle: String,
        buttonTitle: String,
        buttonId: String,
        theme: DeckTheme,
        surfaceStyle: TableSurfaceStyle,
        action: @escaping () -> Void
    ) -> some View {
        VStack(spacing: 12) {
            Text(title)
                .font(.title3.weight(.bold))
                .foregroundStyle(theme.inkPrimaryColor)
            Text(subtitle)
                .font(.subheadline.monospaced())
                .foregroundStyle(theme.inkMutedColor)
                .multilineTextAlignment(.center)
            Button(buttonTitle, action: action)
                .buttonStyle(.borderedProminent)
                .accessibilityIdentifier(buttonId)
        }
        .padding(24)
        .frame(maxWidth: 340)
        .background(theme.cardBgColor)
        .clipShape(RoundedRectangle(cornerRadius: 20, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 20, style: .continuous)
                .strokeBorder(theme.tableAccentColor, lineWidth: 2.5)
        )
        .shadow(color: Color.black.opacity(0.24), radius: 14, y: 6)
    }
}

private struct TabletopSetupSheet: View {
    @Environment(\.dismiss) private var dismiss
    let prefs: AppPreferencesStore
    @Bindable var store: TabletopStore
    @Binding var isEditingText: Bool

    @State private var seatCount: Int
    @State private var targetScore: Int
    @State private var deckChoice: TabletopDeckChoice
    @State private var names: [String]
    @FocusState private var focusedField: Int?

    init(prefs: AppPreferencesStore, store: TabletopStore, isEditingText: Binding<Bool>) {
        self.prefs = prefs
        self.store = store
        self._isEditingText = isEditingText
        self._seatCount = State(initialValue: store.seatCount)
        self._targetScore = State(initialValue: store.targetScore)
        self._deckChoice = State(initialValue: store.deckChoice)
        let existing = prefs.preferences.tabletopPlayerNames
        self._names = State(initialValue: existing.count >= 4 ? existing : ["South", "West", "North", "East"])
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Tabletop Setup")
                .font(.headline)

            VStack(alignment: .leading, spacing: 8) {
                Text("Seated Players")
                    .font(.subheadline.weight(.semibold))
                Picker("Seated Players", selection: $seatCount) {
                    Text("2 Players").tag(2)
                    Text("3 Players").tag(3)
                    Text("4 Players").tag(4)
                }
                .pickerStyle(.segmented)
                .accessibilityIdentifier("tabletop_seat_count_picker")

                ForEach(0..<seatCount, id: \.self) { idx in
                    TextField("Player \(idx + 1)", text: $names[idx])
                        .textFieldStyle(.roundedBorder)
                        .focused($focusedField, equals: idx)
                        .accessibilityIdentifier("tabletop_name_field_\(idx)")
                }
            }

            Divider()

            VStack(alignment: .leading, spacing: 8) {
                Picker("Deck", selection: $deckChoice) {
                    ForEach(TabletopDeckChoice.allCases) { choice in
                        Text(choice.displayName).tag(choice)
                    }
                }

                Stepper("Target Score: \(targetScore) pts", value: $targetScore, in: 3...30)
            }

            HStack {
                Button("Cancel") { dismiss() }
                    .buttonStyle(.bordered)
                Spacer()
                Button("Apply & Deal") {
                    prefs.updateTabletopSettings(
                        seatCount: seatCount,
                        targetScore: targetScore,
                        playerNames: names
                    )
                    store.configure(seatCount: seatCount, targetScore: targetScore, deckChoice: deckChoice)
                    dismiss()
                }
                .buttonStyle(.borderedProminent)
                .accessibilityIdentifier("tabletop_apply_setup_button")
            }
        }
        .padding(18)
        .frame(width: 330)
        .onChange(of: focusedField) { _, newValue in
            isEditingText = (newValue != nil)
        }
    }
}
