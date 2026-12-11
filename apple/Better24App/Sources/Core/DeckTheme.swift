import Foundation
import SwiftUI

public enum TableSurfaceStyle: String, Codable, Sendable, CaseIterable, Identifiable {
    case modernClean = "modern_clean"
    case retroTabletop = "retro_tabletop"

    public var id: String { rawValue }

    public var displayName: String {
        switch self {
        case .modernClean: return "Modern Clean"
        case .retroTabletop: return "Retro Tabletop"
        }
    }
}

public struct DeckPaletteHex: Codable, Sendable, Equatable {
    public let cardBg: String
    public let cardBorder: String
    public let inkPrimary: String
    public let inkRedAccent: String
    public let inkMuted: String
    public let pipColor: String
    public let tableBg: String
    public let tableAccent: String
    public let tileBg: String
    public let tileSelectedBg: String
    public let tileDerivedBg: String
}

public struct DeckTypography: Codable, Sendable, Equatable {
    public let style: String

    public var fontDesign: Font.Design {
        switch style {
        case "serif": return .serif
        case "monospace": return .monospaced
        case "geometric": return .rounded
        default: return .default
        }
    }
}

public struct DeckTheme: Codable, Sendable, Equatable, Identifiable {
    public let id: String
    public let name: String
    public let tagline: String
    public let surfaceTone: String
    public let faceImage: String
    public let backImage: String
    public let palette: DeckPaletteHex
    public let typography: DeckTypography

    public var isDark: Bool {
        surfaceTone == "dark"
    }

    public var faceAssetName: String { "\(id)-face" }
    public var backAssetName: String { "\(id)-back" }
}

public struct DeckAccessibilitySpec: Codable, Sendable, Equatable {
    public let sixNineUnderline: Bool
    public let minNumeralContrastRatio: Double
    public let minPipContrastRatio: Double
}

public struct DeckManifest: Codable, Sendable, Equatable {
    public let schemaVersion: Int
    public let license: String
    public let generator: String
    public let defaultDeckId: String
    public let accessibility: DeckAccessibilitySpec
    public let decks: [DeckTheme]
}

public enum DeckThemeCatalog {
    public static let fallbackDeckID = "linen-classic"

    public static let fallbackManifest = DeckManifest(
        schemaVersion: 1,
        license: "Apache-2.0",
        generator: "Google NanoBanana 3 (original artwork for Better24)",
        defaultDeckId: fallbackDeckID,
        accessibility: DeckAccessibilitySpec(
            sixNineUnderline: true,
            minNumeralContrastRatio: 4.5,
            minPipContrastRatio: 3.0
        ),
        decks: [
            DeckTheme(
                id: "linen-classic",
                name: "Classic Linen",
                tagline: "Warm cotton linen with antique brass filigree",
                surfaceTone: "light",
                faceImage: "linen-classic/face.jpg",
                backImage: "linen-classic/back.jpg",
                palette: DeckPaletteHex(
                    cardBg: "#F6F1E3",
                    cardBorder: "#B89A5B",
                    inkPrimary: "#1A2538",
                    inkRedAccent: "#B81D24",
                    inkMuted: "#5B6472",
                    pipColor: "#8A6826",
                    tableBg: "#164A37",
                    tableAccent: "#C8A45D",
                    tileBg: "#FAF6EB",
                    tileSelectedBg: "#EFE3C2",
                    tileDerivedBg: "#E3ECF7"
                ),
                typography: DeckTypography(style: "serif")
            )
        ]
    )

    public static func loadManifest(from bundle: Bundle = .main) -> DeckManifest {
        let candidateURL =
            bundle.url(forResource: "manifest", withExtension: "json", subdirectory: "Decks")
            ?? bundle.url(forResource: "manifest", withExtension: "json")
        guard let url = candidateURL,
              let data = try? Data(contentsOf: url),
              let decoded = try? JSONDecoder().decode(DeckManifest.self, from: data),
              !decoded.decks.isEmpty else {
            return fallbackManifest
        }
        return decoded
    }

    public static func resolveDeck(id: String?, in manifest: DeckManifest = loadManifest()) -> DeckTheme {
        if let id, let matched = manifest.decks.first(where: { $0.id == id }) {
            return matched
        }
        if let defaultDeck = manifest.decks.first(where: { $0.id == manifest.defaultDeckId }) {
            return defaultDeck
        }
        return manifest.decks[0]
    }
}

public extension Color {
    init(hex: String) {
        let cleaned = hex.trimmingCharacters(in: CharacterSet.alphanumerics.inverted)
        var value: UInt64 = 0
        Scanner(string: cleaned).scanHexInt64(&value)
        let r, g, b: Double
        if cleaned.count == 6 {
            r = Double((value >> 16) & 0xFF) / 255.0
            g = Double((value >> 8) & 0xFF) / 255.0
            b = Double(value & 0xFF) / 255.0
        } else {
            r = 0.5
            g = 0.5
            b = 0.5
        }
        self.init(.sRGB, red: r, green: g, blue: b, opacity: 1.0)
    }
}

public extension DeckTheme {
    var cardBgColor: Color { Color(hex: palette.cardBg) }
    var cardBorderColor: Color { Color(hex: palette.cardBorder) }
    var inkPrimaryColor: Color { Color(hex: palette.inkPrimary) }
    var inkRedAccentColor: Color { Color(hex: palette.inkRedAccent) }
    var inkMutedColor: Color { Color(hex: palette.inkMuted) }
    var pipColor: Color { Color(hex: palette.pipColor) }
    var tableBgColor: Color { Color(hex: palette.tableBg) }
    var tableAccentColor: Color { Color(hex: palette.tableAccent) }
    var tileBgColor: Color { Color(hex: palette.tileBg) }
    var tileSelectedBgColor: Color { Color(hex: palette.tileSelectedBg) }
    var tileDerivedBgColor: Color { Color(hex: palette.tileDerivedBg) }

    func surfaceBackgroundColor(style: TableSurfaceStyle) -> Color {
        switch style {
        case .modernClean:
            return isDark ? Color(hex: "#0D1322") : Color(hex: "#F2F4F7")
        case .retroTabletop:
            return tableBgColor
        }
    }

    func panelBackgroundColor(style: TableSurfaceStyle) -> Color {
        switch style {
        case .modernClean:
            return isDark ? Color(hex: "#162036") : Color.white.opacity(0.92)
        case .retroTabletop:
            return isDark ? Color(hex: "#111A2E").opacity(0.94) : Color(hex: "#FAF6EB").opacity(0.94)
        }
    }

    func chromePrimaryInk(style: TableSurfaceStyle) -> Color {
        switch style {
        case .modernClean:
            return isDark ? Color(hex: "#F5EAD2") : Color(hex: "#162032")
        case .retroTabletop:
            return Color(hex: "#F7F3E6")
        }
    }

    func chromeSecondaryInk(style: TableSurfaceStyle) -> Color {
        switch style {
        case .modernClean:
            return isDark ? Color(hex: "#A7B3C7") : Color(hex: "#4B5565")
        case .retroTabletop:
            return Color(hex: "#D5DFD8")
        }
    }
}
