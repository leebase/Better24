import Better24Engine
import SwiftUI

public struct TileMergerTrayView: View {
    public let tiles: [Tile]
    public let selectedLeftTileId: Int?
    public let selectedOp: Op?
    public let theme: DeckTheme
    public let compact: Bool
    public let isDisabled: Bool
    public let identifierPrefix: String
    public let onTapTile: (Int) -> Void
    public let onTapOp: (Op) -> Void

    public init(
        tiles: [Tile],
        selectedLeftTileId: Int?,
        selectedOp: Op?,
        theme: DeckTheme,
        compact: Bool = false,
        isDisabled: Bool = false,
        identifierPrefix: String = "solo",
        onTapTile: @escaping (Int) -> Void,
        onTapOp: @escaping (Op) -> Void
    ) {
        self.tiles = tiles
        self.selectedLeftTileId = selectedLeftTileId
        self.selectedOp = selectedOp
        self.theme = theme
        self.compact = compact
        self.isDisabled = isDisabled
        self.identifierPrefix = identifierPrefix
        self.onTapTile = onTapTile
        self.onTapOp = onTapOp
    }

    public var body: some View {
        VStack(spacing: compact ? 10 : 14) {
            // Number tiles row
            HStack(spacing: compact ? 8 : 12) {
                ForEach(Array(tiles.enumerated()), id: \.element.id) { idx, tile in
                    let isSelected = selectedLeftTileId == tile.id
                    let bg = isSelected
                        ? theme.tileSelectedBgColor
                        : (tile.isDerived ? theme.tileDerivedBgColor : theme.tileBgColor)

                    Button {
                        onTapTile(tile.id)
                    } label: {
                        VStack(spacing: 2) {
                            Text(tile.value.displayString)
                                .font(.system(
                                    size: compact ? 22 : 28,
                                    weight: .bold,
                                    design: theme.typography.fontDesign
                                ))
                                .foregroundStyle(theme.inkPrimaryColor)
                                .lineLimit(1)
                                .minimumScaleFactor(0.55)

                            if tile.isDerived {
                                Text(tile.expr)
                                    .font(.system(size: compact ? 10 : 11, weight: .medium, design: .monospaced))
                                    .foregroundStyle(theme.inkMutedColor)
                                    .lineLimit(1)
                                    .minimumScaleFactor(0.6)
                            }
                        }
                        .frame(maxWidth: .infinity)
                        .frame(height: compact ? 56 : 70)
                        .padding(.horizontal, 6)
                        .background(bg)
                        .clipShape(RoundedRectangle(cornerRadius: compact ? 12 : 14, style: .continuous))
                        .overlay(
                            RoundedRectangle(cornerRadius: compact ? 12 : 14, style: .continuous)
                                .strokeBorder(
                                    isSelected ? theme.tableAccentColor : theme.cardBorderColor.opacity(0.85),
                                    lineWidth: isSelected ? 3 : 1.5
                                )
                        )
                        .shadow(color: Color.black.opacity(isSelected ? 0.18 : 0.06), radius: isSelected ? 6 : 2, y: 2)
                    }
                    .buttonStyle(.plain)
                    .disabled(isDisabled)
                    .accessibilityIdentifier("\(identifierPrefix)_tile_\(idx)")
                    .accessibilityLabel("Tile \(tile.value.displayString)")
                    .accessibilityAddTraits(isSelected ? .isSelected : [])
                }
            }

            // Operator buttons row
            HStack(spacing: compact ? 8 : 12) {
                ForEach(Op.allCases, id: \.rawValue) { op in
                    let isOpSelected = selectedOp == op
                    Button {
                        onTapOp(op)
                    } label: {
                        Text(Self.glyph(for: op))
                            .font(.system(size: compact ? 22 : 26, weight: .bold, design: .rounded))
                            .foregroundStyle(isOpSelected ? theme.cardBgColor : theme.inkPrimaryColor)
                            .frame(maxWidth: .infinity)
                            .frame(height: compact ? 44 : 52)
                            .background(isOpSelected ? theme.tableAccentColor : theme.tileBgColor)
                            .clipShape(RoundedRectangle(cornerRadius: compact ? 10 : 12, style: .continuous))
                            .overlay(
                                RoundedRectangle(cornerRadius: compact ? 10 : 12, style: .continuous)
                                    .strokeBorder(theme.cardBorderColor.opacity(0.8), lineWidth: 1.5)
                            )
                    }
                    .buttonStyle(.plain)
                    .disabled(isDisabled)
                    .accessibilityIdentifier("\(identifierPrefix)_op_\(op.rawValue)")
                    .accessibilityLabel(Self.accessibilityName(for: op))
                }
            }
        }
    }

    public static func glyph(for op: Op) -> String {
        switch op {
        case .add: return "+"
        case .sub: return "−"
        case .mul: return "×"
        case .div: return "÷"
        }
    }

    public static func accessibilityName(for op: Op) -> String {
        switch op {
        case .add: return "Add"
        case .sub: return "Subtract"
        case .mul: return "Multiply"
        case .div: return "Divide"
        }
    }
}

public struct ReductionStepsListView: View {
    public let history: [HistoryEntry]
    public let theme: DeckTheme

    public init(history: [HistoryEntry], theme: DeckTheme) {
        self.history = history
        self.theme = theme
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            if history.isEmpty {
                Text("Pick two tiles and an operator to reach 24.")
                    .font(.caption)
                    .foregroundStyle(theme.inkMutedColor)
            } else {
                ForEach(Array(history.enumerated()), id: \.offset) { idx, entry in
                    let leftTile = entry.previousTiles.first(where: { $0.id == entry.leftTileId })
                    let rightTile = entry.previousTiles.first(where: { $0.id == entry.rightTileId })
                    let leftStr = leftTile?.value.displayString ?? "?"
                    let rightStr = rightTile?.value.displayString ?? "?"
                    HStack(spacing: 6) {
                        Text("\(idx + 1).")
                            .font(.caption.monospacedDigit().weight(.semibold))
                            .foregroundStyle(theme.inkMutedColor)
                        Text("\(leftStr) \(TileMergerTrayView.glyph(for: entry.op)) \(rightStr) = \(entry.resultTile.value.displayString)")
                            .font(.subheadline.monospaced().weight(.semibold))
                            .foregroundStyle(theme.inkPrimaryColor)
                        Spacer()
                    }
                }
            }
        }
    }
}
