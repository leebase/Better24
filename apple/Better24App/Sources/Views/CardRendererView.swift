import Better24Engine
import SwiftUI

public struct DiamondShape: Shape {
    public func path(in rect: CGRect) -> Path {
        var path = Path()
        path.move(to: CGPoint(x: rect.midX, y: rect.minY))
        path.addLine(to: CGPoint(x: rect.maxX, y: rect.midY))
        path.addLine(to: CGPoint(x: rect.midX, y: rect.maxY))
        path.addLine(to: CGPoint(x: rect.minX, y: rect.midY))
        path.closeSubpath()
        return path
    }
}

public struct DifficultyDiamondsView: View {
    public let dots: Int
    public let color: Color
    public var size: CGFloat = 12

    public init(dots: Int, color: Color, size: CGFloat = 12) {
        self.dots = min(3, max(0, dots))
        self.color = color
        self.size = size
    }

    public var body: some View {
        HStack(spacing: max(4, size * 0.45)) {
            ForEach(0..<dots, id: \.self) { _ in
                DiamondShape()
                    .fill(color)
                    .frame(width: size, height: size)
            }
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(dots == 0 ? "No solution" : "Difficulty \(dots) of 3")
    }
}

public struct ClassicNumeralView: View {
    public let slot: ClassicSlotDisplay
    public let theme: DeckTheme
    public let fontSize: CGFloat

    public init(slot: ClassicSlotDisplay, theme: DeckTheme, fontSize: CGFloat) {
        self.slot = slot
        self.theme = theme
        self.fontSize = fontSize
    }

    public var body: some View {
        let isSixOrNine = slot.redHighlight || slot.value == 6 || slot.value == 9
        let ink = isSixOrNine ? theme.inkRedAccentColor : theme.inkPrimaryColor
        let boxSide = fontSize * 1.45

        VStack(spacing: max(2, fontSize * 0.04)) {
            Text("\(slot.value)")
                .font(.system(size: fontSize, weight: .bold, design: theme.typography.fontDesign))
                .foregroundStyle(ink)
                .lineLimit(1)
                .minimumScaleFactor(0.6)

            if isSixOrNine {
                RoundedRectangle(cornerRadius: 2)
                    .fill(ink)
                    .frame(width: fontSize * 0.54, height: max(3, fontSize * 0.09))
                    .accessibilityIdentifier("six_nine_underline_\(slot.value)")
            }
        }
        .frame(width: boxSide, height: boxSide)
        .rotationEffect(.degrees(Double(slot.rotationDeg)))
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(isSixOrNine ? "\(slot.value), underlined" : "\(slot.value)")
    }
}

public struct ClassicSquareCardView: View {
    public let card: ActiveDealCard
    public let theme: DeckTheme
    public let cardSize: CGFloat

    public init(card: ActiveDealCard, theme: DeckTheme, cardSize: CGFloat) {
        self.card = card
        self.theme = theme
        self.cardSize = cardSize
    }

    public var body: some View {
        let slots = card.classicSlots ?? card.hand.enumerated().map { idx, val in
            ClassicSlotDisplay(value: val, redHighlight: val == 6 || val == 9, rotationDeg: [0, 90, 180, 270][idx])
        }
        let numeralSize = max(26, cardSize * 0.19)
        let cornerRadius = max(16, cardSize * 0.08)

        ZStack {
            RoundedRectangle(cornerRadius: cornerRadius, style: .continuous)
                .fill(theme.cardBgColor)

            Image(theme.faceAssetName)
                .resizable()
                .scaledToFill()
                .opacity(theme.isDark ? 0.24 : 0.16)
                .clipShape(RoundedRectangle(cornerRadius: cornerRadius, style: .continuous))

            RoundedRectangle(cornerRadius: cornerRadius, style: .continuous)
                .strokeBorder(theme.cardBorderColor, lineWidth: max(2.5, cardSize * 0.015))

            RoundedRectangle(cornerRadius: max(12, cornerRadius - 7), style: .continuous)
                .strokeBorder(theme.cardBorderColor.opacity(0.45), lineWidth: 1)
                .padding(8)

            // Center diamond medallion
            ZStack {
                Circle()
                    .fill(theme.cardBgColor.opacity(0.92))
                    .frame(width: cardSize * 0.24, height: cardSize * 0.24)
                Circle()
                    .strokeBorder(theme.cardBorderColor.opacity(0.7), lineWidth: 1.5)
                    .frame(width: cardSize * 0.24, height: cardSize * 0.24)
                if let dots = card.analysis.difficultyDots {
                    DifficultyDiamondsView(
                        dots: dots,
                        color: theme.pipColor,
                        size: max(9, cardSize * 0.044)
                    )
                } else {
                    Text("No-Sol?")
                        .font(.system(size: max(8, cardSize * 0.044), weight: .bold))
                        .foregroundStyle(theme.inkMutedColor)
                }
            }

            // 4 Cardinal Quadrant Numerals:
            // slot 0: Bottom (0°), slot 1: Left (90°), slot 2: Top (180°), slot 3: Right (270°)
            VStack {
                if slots.count > 2 {
                    ClassicNumeralView(slot: slots[2], theme: theme, fontSize: numeralSize)
                }
                Spacer()
                if slots.count > 0 {
                    ClassicNumeralView(slot: slots[0], theme: theme, fontSize: numeralSize)
                }
            }
            .padding(.vertical, cardSize * 0.055)

            HStack {
                if slots.count > 1 {
                    ClassicNumeralView(slot: slots[1], theme: theme, fontSize: numeralSize)
                }
                Spacer()
                if slots.count > 3 {
                    ClassicNumeralView(slot: slots[3], theme: theme, fontSize: numeralSize)
                }
            }
            .padding(.horizontal, cardSize * 0.055)
        }
        .frame(width: cardSize, height: cardSize)
        .shadow(color: Color.black.opacity(theme.isDark ? 0.42 : 0.14), radius: 14, y: 6)
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("classic_card_view")
    }
}

public struct SinglePlayingCardView: View {
    public let playingCard: PlayingCardDisplay
    public let theme: DeckTheme
    public let width: CGFloat

    public init(playingCard: PlayingCardDisplay, theme: DeckTheme, width: CGFloat) {
        self.playingCard = playingCard
        self.theme = theme
        self.width = width
    }

    private var rankLabel: String {
        switch playingCard.rank {
        case 1: return "A"
        case 11: return "J"
        case 12: return "Q"
        case 13: return "K"
        default: return "\(playingCard.rank)"
        }
    }

    private var suitGlyph: String {
        switch playingCard.suit {
        case .spades: return "♠"
        case .hearts: return "♥"
        case .diamonds: return "♦"
        case .clubs: return "♣"
        }
    }

    private var isRedSuit: Bool {
        playingCard.suit == .hearts || playingCard.suit == .diamonds
    }

    public var body: some View {
        let height = width * 1.38
        let ink = isRedSuit ? theme.inkRedAccentColor : theme.inkPrimaryColor

        ZStack {
            RoundedRectangle(cornerRadius: max(10, width * 0.11), style: .continuous)
                .fill(theme.cardBgColor)

            Image(theme.faceAssetName)
                .resizable()
                .scaledToFill()
                .opacity(theme.isDark ? 0.22 : 0.15)
                .clipShape(RoundedRectangle(cornerRadius: max(10, width * 0.11), style: .continuous))

            RoundedRectangle(cornerRadius: max(10, width * 0.11), style: .continuous)
                .strokeBorder(theme.cardBorderColor, lineWidth: 2)

            VStack {
                HStack {
                    VStack(spacing: 0) {
                        Text(rankLabel)
                            .font(.system(size: width * 0.22, weight: .bold, design: theme.typography.fontDesign))
                        Text(suitGlyph)
                            .font(.system(size: width * 0.18))
                    }
                    .foregroundStyle(ink)
                    Spacer()
                }
                Spacer()
                HStack {
                    Spacer()
                    if playingCard.rank == 1 || playingCard.rank >= 11 {
                        Text("=\(playingCard.rank)")
                            .font(.system(size: max(10, width * 0.14), weight: .semibold, design: .monospaced))
                            .padding(.horizontal, 5)
                            .padding(.vertical, 2)
                            .background(theme.tileDerivedBgColor.opacity(0.9))
                            .foregroundStyle(theme.inkPrimaryColor)
                            .clipShape(Capsule())
                    }
                }
            }
            .padding(max(6, width * 0.09))

            Text(suitGlyph)
                .font(.system(size: width * 0.42))
                .foregroundStyle(ink)
        }
        .frame(width: width, height: height)
        .shadow(color: Color.black.opacity(theme.isDark ? 0.35 : 0.12), radius: 8, y: 4)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("\(rankLabel) of \(playingCard.suit.rawValue), value \(playingCard.rank)")
    }
}

public struct PlayingCardsHandView: View {
    public let card: ActiveDealCard
    public let theme: DeckTheme
    public let compact: Bool
    public let containerWidth: CGFloat

    public init(card: ActiveDealCard, theme: DeckTheme, compact: Bool, containerWidth: CGFloat) {
        self.card = card
        self.theme = theme
        self.compact = compact
        self.containerWidth = containerWidth
    }

    public var body: some View {
        let playingCards = card.playingCards ?? []
        VStack(spacing: 10) {
            if compact {
                let cardW = min(98, max(72, (containerWidth - 48) / 2.3))
                LazyVGrid(columns: [GridItem(.fixed(cardW), spacing: 12), GridItem(.fixed(cardW), spacing: 12)], spacing: 10) {
                    ForEach(playingCards, id: \.id) { pc in
                        SinglePlayingCardView(playingCard: pc, theme: theme, width: cardW)
                    }
                }
            } else {
                let cardW = min(116, max(76, (containerWidth - 60) / 4.3))
                HStack(spacing: 12) {
                    ForEach(playingCards, id: \.id) { pc in
                        SinglePlayingCardView(playingCard: pc, theme: theme, width: cardW)
                    }
                }
            }

            HStack(spacing: 8) {
                if let dots = card.analysis.difficultyDots, card.analysis.solvable {
                    DifficultyDiamondsView(dots: dots, color: theme.pipColor, size: 11)
                    Text(difficultyWord(dots))
                        .font(.caption.weight(.semibold))
                        .foregroundStyle(theme.inkMutedColor)
                } else {
                    Text("No-Sol?")
                        .font(.caption.weight(.semibold))
                        .foregroundStyle(theme.inkMutedColor)
                        .accessibilityIdentifier("playing_cards_no_sol_badge")
                }
            }
            .padding(.horizontal, 12)
            .padding(.vertical, 5)
            .background(theme.cardBgColor.opacity(0.9))
            .clipShape(Capsule())
            .overlay(Capsule().strokeBorder(theme.cardBorderColor.opacity(0.6), lineWidth: 1))
        }
        .accessibilityIdentifier("playing_cards_hand_view")
    }

    private func difficultyWord(_ dots: Int) -> String {
        switch dots {
        case 1: return "Easy"
        case 2: return "Medium"
        default: return "Hard"
        }
    }
}

public struct DeckPreviewThumbnail: View {
    public let deck: DeckTheme
    public let isSelected: Bool

    public init(deck: DeckTheme, isSelected: Bool) {
        self.deck = deck
        self.isSelected = isSelected
    }

    public var body: some View {
        ZStack(alignment: .bottomTrailing) {
            Image(deck.faceAssetName)
                .resizable()
                .scaledToFill()
                .frame(width: 44, height: 44)
                .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                .overlay(
                    RoundedRectangle(cornerRadius: 8, style: .continuous)
                        .strokeBorder(isSelected ? Color.accentColor : deck.cardBorderColor, lineWidth: isSelected ? 2.5 : 1.5)
                )
        }
    }
}
