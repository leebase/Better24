import Better24Engine
import SwiftUI
#if os(iOS)
import UIKit
#endif

@main
struct Better24App: App {
    @Environment(\.scenePhase) private var scenePhase

    @State private var prefsStore: AppPreferencesStore
    @State private var soloStore: SoloGameStore
    @State private var tabletopStore: TabletopStore

    init() {
        let args = ProcessInfo.processInfo.arguments

        let persistence: LocalPersistenceStore
        if args.contains("-UITestEphemeralStore") {
            let tempDir = FileManager.default.temporaryDirectory
                .appendingPathComponent("Better24UITest-\(UUID().uuidString)", isDirectory: true)
            persistence = LocalPersistenceStore(
                fileURL: tempDir.appendingPathComponent("state.json")
            )
        } else {
            persistence = LocalPersistenceStore()
        }

        let prefs = AppPreferencesStore(persistence: persistence)

        if let deckIdx = args.firstIndex(of: "-UITestDeck"), deckIdx + 1 < args.count {
            prefs.selectDeck(id: args[deckIdx + 1])
        }
        if let surfaceIdx = args.firstIndex(of: "-UITestSurface"), surfaceIdx + 1 < args.count,
           let style = TableSurfaceStyle(rawValue: args[surfaceIdx + 1]) {
            prefs.tableSurfaceStyle = style
        }
        if let destIdx = args.firstIndex(of: "-UITestDestination"), destIdx + 1 < args.count,
           let dest = AppDestination(rawValue: args[destIdx + 1]) {
            prefs.destination = dest
        }

        let customSeed: UInt64? = {
            if let seedIdx = args.firstIndex(of: "-UITestSeed"), seedIdx + 1 < args.count,
               let parsed = UInt64(args[seedIdx + 1]) {
                return parsed
            }
            return nil
        }()

        let seedGen: @Sendable () -> UInt64 = {
            if let customSeed { return customSeed }
            return UInt64.random(in: 1...UInt64.max)
        }

        let solo = SoloGameStore(preferencesStore: prefs, seedGenerator: seedGen)
        let tabletop = TabletopStore(preferencesStore: prefs, seedGenerator: seedGen)

        let deterministicHand: [Int]? = {
            if let idx = args.firstIndex(of: "-UITestClassicHand"), idx + 1 < args.count {
                let parsed = args[idx + 1].split(separator: ",").compactMap { Int($0) }
                if parsed.count == 4 { return parsed }
            }
            if args.contains("-UITestDeterministicHand") {
                return [3, 3, 8, 8]
            }
            return nil
        }()

        if let hand = deterministicHand,
           let card = try? ActiveDealCard.makeDeterministicClassic(hand: hand) {
            solo.loadDeterministicCardsForTesting([card])
            tabletop.loadDeterministicMatchForTesting(cards: [card], seatCount: 4, targetScore: 10)
            if let claimIdx = args.firstIndex(of: "-UITestClaimSeat"),
               claimIdx + 1 < args.count,
               let seatId = Int(args[claimIdx + 1]) {
                tabletop.claim(seatId: seatId)
            }
        }

        _prefsStore = State(initialValue: prefs)
        _soloStore = State(initialValue: solo)
        _tabletopStore = State(initialValue: tabletop)
        prefs.reconcileLifecycle(isSceneActive: true, soloStore: solo, tabletopStore: tabletop)
    }

    var body: some Scene {
        WindowGroup {
            rootContentView
                .onAppear {
                    prefsStore.reconcileLifecycle(
                        isSceneActive: scenePhase == .active,
                        soloStore: soloStore,
                        tabletopStore: tabletopStore
                    )
                    let hasDeterministic = ProcessInfo.processInfo.arguments.contains("-UITestDeterministicHand")
                        || ProcessInfo.processInfo.arguments.contains("-UITestClassicHand")
                    if !hasDeterministic {
                        soloStore.bootstrapIfNeeded()
                        tabletopStore.bootstrapIfNeeded()
                    }
                }
                .onChange(of: scenePhase) { _, newPhase in
                    prefsStore.reconcileLifecycle(
                        isSceneActive: newPhase == .active,
                        soloStore: soloStore,
                        tabletopStore: tabletopStore
                    )
                }
                .preferredColorScheme(prefsStore.activeDeck.isDark ? .dark : .light)
        }
        #if os(macOS)
        .defaultSize(width: 1180, height: 780)
        #endif
        .commands {
            CommandMenu("Game") {
                Button("New Deal / Rematch") {
                    if prefsStore.destination == .tabletop {
                        tabletopStore.rematch()
                    } else {
                        soloStore.startNewSession()
                    }
                }
                .keyboardShortcut("n", modifiers: .command)

                Button("Undo Step") {
                    if prefsStore.destination == .tabletop {
                        tabletopStore.undo()
                    } else {
                        soloStore.undo()
                    }
                }
                .keyboardShortcut("z", modifiers: .command)

                Button("Reset Tiles") {
                    if prefsStore.destination == .tabletop {
                        tabletopStore.resetTiles()
                    } else {
                        soloStore.resetTiles()
                    }
                }
                .keyboardShortcut("r", modifiers: .command)

                Button("Reveal Hint") {
                    if prefsStore.destination == .solo {
                        soloStore.revealNextHint()
                    }
                }
                .keyboardShortcut("h", modifiers: [.command, .shift])
                .disabled(prefsStore.destination != .solo)

                Divider()

                Button("Solo & Arena") {
                    switchDestination(.solo)
                }

                Button("4-Sided Tabletop") {
                    switchDestination(.tabletop)
                }
            }

            CommandMenu("Decks") {
                ForEach(Array(prefsStore.manifest.decks.prefix(4).enumerated()), id: \.element.id) { idx, deck in
                    Button(deck.name) {
                        prefsStore.selectDeck(id: deck.id)
                    }
                    .keyboardShortcut(KeyEquivalent(Character("\(idx + 1)")), modifiers: .command)
                }
            }
        }
    }

    @ViewBuilder
    private var rootContentView: some View {
        #if os(iOS)
        if UIDevice.current.userInterfaceIdiom == .phone {
            PhoneRootView(prefs: prefsStore, soloStore: soloStore)
        } else {
            padOrMacContentView
        }
        #else
        padOrMacContentView
        #endif
    }

    @ViewBuilder
    private var padOrMacContentView: some View {
        switch prefsStore.destination {
        case .solo:
            PadWorkspaceView(
                prefs: prefsStore,
                soloStore: soloStore,
                onSelectDestination: { switchDestination($0) }
            )
        case .tabletop:
            PadTabletopView(
                prefs: prefsStore,
                store: tabletopStore,
                onSelectDestination: { switchDestination($0) }
            )
        }
    }

    private func switchDestination(_ newDestination: AppDestination) {
        prefsStore.switchDestination(
            newDestination,
            soloStore: soloStore,
            tabletopStore: tabletopStore,
            isSceneActive: scenePhase == .active
        )
    }
}
