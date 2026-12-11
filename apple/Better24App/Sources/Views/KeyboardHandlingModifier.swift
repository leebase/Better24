import Better24Engine
import SwiftUI
#if os(macOS)
import AppKit
#elseif os(iOS)
import UIKit
#endif

public enum KeyboardInputGuard {
    @MainActor
    public static var isTextInputActive: Bool {
        #if os(macOS)
        if let responder = NSApp.keyWindow?.firstResponder, responder is NSTextView {
            return true
        }
        return false
        #elseif os(iOS)
        return UIResponder.currentFirstResponderIsTextInput
        #else
        return false
        #endif
    }

    /// Pure classifier for unit testing key handling & repeat suppression.
    public static func classifySoloKey(
        character: String,
        isRepeat: Bool,
        isEditingText: Bool
    ) -> SoloKeyCommand? {
        guard !isRepeat, !isEditingText else { return nil }
        switch character {
        case "1": return .selectTile(0)
        case "2": return .selectTile(1)
        case "3": return .selectTile(2)
        case "4": return .selectTile(3)
        case "+", "=": return .selectOp(.add)
        case "-", "\u{2212}": return .selectOp(.sub)
        case "*", "x", "X", "\u{00d7}": return .selectOp(.mul)
        case "/", "\u{00f7}": return .selectOp(.div)
        default: return nil
        }
    }

    public static func classifyTabletopBuzzer(
        character: String,
        isRepeat: Bool,
        isEditingText: Bool
    ) -> String? {
        guard !isRepeat, !isEditingText else { return nil }
        let upper = character.uppercased()
        if ["Q", "P", "Z", "M"].contains(upper) {
            return upper
        }
        return nil
    }
}

public enum SoloKeyCommand: Sendable, Equatable {
    case selectTile(Int)
    case selectOp(Op)
    case undo
    case clearSelection
}

#if os(iOS)
private extension UIResponder {
    private weak static var _currentFirstResponder: UIResponder?

    static var currentFirstResponderIsTextInput: Bool {
        _currentFirstResponder = nil
        UIApplication.shared.sendAction(#selector(findFirstResponder(_:)), to: nil, from: nil, for: nil)
        guard let responder = _currentFirstResponder else { return false }
        return responder is UITextField || responder is UITextView
    }

    @objc func findFirstResponder(_ sender: Any) {
        UIResponder._currentFirstResponder = self
    }
}
#endif

public struct SoloKeyboardShortcutsModifier: ViewModifier {
    let store: SoloGameStore
    let isEditingText: Bool
    @FocusState private var isFocused: Bool

    public func body(content: Content) -> some View {
        content
            .background {
                Color.clear
                    .allowsHitTesting(false)
                    .focusable()
                    .focused($isFocused)
                    .focusEffectDisabled()
                    .onAppear {
                        isFocused = true
                    }
            }
            .onKeyPress(phases: .down) { press in
                guard !isEditingText, !KeyboardInputGuard.isTextInputActive else {
                    return .ignored
                }
                if press.key == .delete || press.key == .deleteForward {
                    store.undo()
                    return .handled
                }
                if press.key == .escape {
                    store.clearSelection()
                    return .handled
                }
                if let cmd = KeyboardInputGuard.classifySoloKey(
                    character: press.characters,
                    isRepeat: false,
                    isEditingText: false
                ) {
                    switch cmd {
                    case let .selectTile(idx):
                        store.selectTileByPosition(idx)
                    case let .selectOp(op):
                        store.tapOperator(op)
                    case .undo:
                        store.undo()
                    case .clearSelection:
                        store.clearSelection()
                    }
                    return .handled
                }
                return .ignored
            }
    }
}

public struct TabletopKeyboardShortcutsModifier: ViewModifier {
    let store: TabletopStore
    let isEditingText: Bool
    @FocusState private var isFocused: Bool

    public func body(content: Content) -> some View {
        content
            .background {
                Color.clear
                    .allowsHitTesting(false)
                    .focusable()
                    .focused($isFocused)
                    .focusEffectDisabled()
                    .onAppear {
                        isFocused = true
                    }
                    .onChange(of: store.phase) { _, _ in
                        if !isEditingText {
                            isFocused = true
                        }
                    }
            }
            .onKeyPress(phases: .down) { press in
                guard !isEditingText, !KeyboardInputGuard.isTextInputActive else {
                    return .ignored
                }
                if press.key == .delete || press.key == .deleteForward {
                    store.undo()
                    return .handled
                }
                if press.key == .escape {
                    store.clearSelection()
                    return .handled
                }
                if case .openForClaims = store.phase,
                   let buzzer = KeyboardInputGuard.classifyTabletopBuzzer(
                       character: press.characters,
                       isRepeat: false,
                       isEditingText: false
                   ) {
                    store.claimByBuzzerKey(buzzer)
                    return .handled
                }
                if case .claimed = store.phase,
                   let cmd = KeyboardInputGuard.classifySoloKey(
                       character: press.characters,
                       isRepeat: false,
                       isEditingText: false
                   ) {
                    switch cmd {
                    case let .selectTile(idx):
                        store.selectTileByPosition(idx)
                    case let .selectOp(op):
                        store.tapOperator(op)
                    case .undo:
                        store.undo()
                    case .clearSelection:
                        store.clearSelection()
                    }
                    return .handled
                }
                return .ignored
            }
    }
}
