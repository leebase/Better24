import Foundation

public struct Tile: Sendable, Equatable {
    public let id: Int
    public let value: Rational
    public let expr: String
    public let prec: Int
    public let isDerived: Bool

    public init(id: Int, value: Rational, expr: String, prec: Int, isDerived: Bool) {
        self.id = id
        self.value = value
        self.expr = expr
        self.prec = prec
        self.isDerived = isDerived
    }
}

public struct HistoryEntry: Sendable, Equatable {
    public let leftTileId: Int
    public let rightTileId: Int
    public let op: Op
    public let resultTile: Tile
    public let previousTiles: [Tile]
}

public enum ReducerStatus: String, Sendable, Equatable {
    case inProgress = "in_progress"
    case solved = "solved"
    case deadEnd = "dead_end"
}

public struct ReducerState: Sendable, Equatable {
    public let tiles: [Tile]
    public let nextTileId: Int
    public let history: [HistoryEntry]
    public let revision: Int
    public let status: ReducerStatus
}

private func computeStatus(_ tiles: [Tile]) -> ReducerStatus {
    if tiles.count == 1 {
        return tiles[0].value == Rational.target24 ? .solved : .deadEnd
    }
    return .inProgress
}

public func createReducerState(_ rawHand: [Int]) throws(EngineError) -> ReducerState {
    let hand = try validateHand(rawHand)
    var tiles: [Tile] = []
    tiles.reserveCapacity(4)
    for i in 0..<4 {
        let v = hand[i]
        tiles.append(
            Tile(
                id: i,
                value: try Rational.make(Int64(v), 1),
                expr: String(v),
                prec: 3,
                isDerived: false
            )
        )
    }
    return ReducerState(
        tiles: tiles,
        nextTileId: 4,
        history: [],
        revision: 0,
        status: .inProgress
    )
}

public func applyStep(
    _ state: ReducerState,
    leftTileId: Int,
    opRaw: String,
    rightTileId: Int
) throws(EngineError) -> ReducerState {
    guard let op = Op(rawValue: opRaw) else {
        throw EngineError(.invalidOp)
    }
    return try applyStep(state, leftTileId: leftTileId, op: op, rightTileId: rightTileId)
}

public func applyStep(
    _ state: ReducerState,
    leftTileId: Int,
    op: Op,
    rightTileId: Int
) throws(EngineError) -> ReducerState {
    if state.tiles.count < 2 {
        throw EngineError(.terminalState)
    }
    if leftTileId == rightTileId {
        throw EngineError(.sameTile)
    }
    guard let leftIndex = state.tiles.firstIndex(where: { $0.id == leftTileId }),
          let rightIndex = state.tiles.firstIndex(where: { $0.id == rightTileId }) else {
        throw EngineError(.unknownTile)
    }

    let left = state.tiles[leftIndex]
    let right = state.tiles[rightIndex]
    let value = try Rational.evalOp(left.value, op, right.value)

    let parentPrec = (op == .add || op == .sub) ? 1 : 2
    let leftExpr = left.prec < parentPrec ? "(\(left.expr))" : left.expr
    let rightExpr = (right.isDerived && right.prec <= parentPrec) ? "(\(right.expr))" : right.expr
    let opStr: String
    switch op {
    case .add: opStr = " + "
    case .sub: opStr = " - "
    case .mul: opStr = " * "
    case .div: opStr = " / "
    }

    let resultTile = Tile(
        id: state.nextTileId,
        value: value,
        expr: "\(leftExpr)\(opStr)\(rightExpr)",
        prec: parentPrec,
        isDerived: true
    )

    let insertIndex = min(leftIndex, rightIndex)
    var nextTiles: [Tile] = []
    nextTiles.reserveCapacity(state.tiles.count - 1)
    for i in 0..<state.tiles.count {
        if i == insertIndex {
            nextTiles.append(resultTile)
        }
        if i != leftIndex && i != rightIndex {
            nextTiles.append(state.tiles[i])
        }
    }

    var nextHistory = state.history
    nextHistory.append(
        HistoryEntry(
            leftTileId: leftTileId,
            rightTileId: rightTileId,
            op: op,
            resultTile: resultTile,
            previousTiles: state.tiles
        )
    )

    return ReducerState(
        tiles: nextTiles,
        nextTileId: state.nextTileId + 1,
        history: nextHistory,
        revision: state.revision + 1,
        status: computeStatus(nextTiles)
    )
}

public func undoStep(_ state: ReducerState) -> ReducerState {
    guard let last = state.history.last else {
        return state
    }
    var nextHistory = state.history
    nextHistory.removeLast()
    return ReducerState(
        tiles: last.previousTiles,
        nextTileId: state.nextTileId - 1,
        history: nextHistory,
        revision: state.revision + 1,
        status: computeStatus(last.previousTiles)
    )
}

public func resetReducerState(_ state: ReducerState) -> ReducerState {
    let initialTiles = state.history.first?.previousTiles ?? state.tiles
    return ReducerState(
        tiles: initialTiles,
        nextTileId: 4,
        history: [],
        revision: state.revision + 1,
        status: .inProgress
    )
}
