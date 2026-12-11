import Foundation

public enum BotSkillLevel: String, Sendable, Equatable, CaseIterable {
    case easy
    case medium
    case hard
    case master
}

public struct ExecutionStep: Sendable, Equatable {
    public let leftTileId: Int
    public let op: Op
    public let rightTileId: Int
}

public struct BotDecision: Sendable, Equatable {
    public let willSolve: Bool
    public let claimTimeMs: Int
    public let solveDurationMs: Int
    public let chosenSolution: SolutionSummary?
    public let executionSteps: [ExecutionStep]
}

private struct BotTableEntry: Sendable {
    let basePct: Int
    let fracPct: Int
    let claimMin: Int
    let claimMax: Int
    let solveMin: Int
    let solveMax: Int
}

private func botTableEntry(skill: BotSkillLevel, dots: Int) -> BotTableEntry {
    switch (skill, dots) {
    case (.easy, 1):
        return BotTableEntry(basePct: 85, fracPct: 85, claimMin: 7000, claimMax: 13000, solveMin: 2500, solveMax: 4500)
    case (.easy, 2):
        return BotTableEntry(basePct: 60, fracPct: 60, claimMin: 10000, claimMax: 18000, solveMin: 3500, solveMax: 6000)
    case (.easy, 3):
        return BotTableEntry(basePct: 30, fracPct: 15, claimMin: 14000, claimMax: 24000, solveMin: 4500, solveMax: 7500)
    case (.medium, 1):
        return BotTableEntry(basePct: 95, fracPct: 95, claimMin: 4500, claimMax: 8500, solveMin: 1800, solveMax: 3200)
    case (.medium, 2):
        return BotTableEntry(basePct: 80, fracPct: 80, claimMin: 6500, claimMax: 12500, solveMin: 2400, solveMax: 4200)
    case (.medium, 3):
        return BotTableEntry(basePct: 55, fracPct: 35, claimMin: 9500, claimMax: 16500, solveMin: 3200, solveMax: 5500)
    case (.hard, 1):
        return BotTableEntry(basePct: 99, fracPct: 99, claimMin: 2800, claimMax: 5200, solveMin: 1200, solveMax: 2200)
    case (.hard, 2):
        return BotTableEntry(basePct: 92, fracPct: 92, claimMin: 4000, claimMax: 7500, solveMin: 1600, solveMax: 2800)
    case (.hard, 3):
        return BotTableEntry(basePct: 80, fracPct: 70, claimMin: 5500, claimMax: 10500, solveMin: 2200, solveMax: 3800)
    case (.master, 1):
        return BotTableEntry(basePct: 100, fracPct: 100, claimMin: 1600, claimMax: 3000, solveMin: 800, solveMax: 1400)
    case (.master, 2):
        return BotTableEntry(basePct: 98, fracPct: 98, claimMin: 2200, claimMax: 4200, solveMin: 1000, solveMax: 1800)
    default: // (.master, 3)
        return BotTableEntry(basePct: 95, fracPct: 92, claimMin: 3000, claimMax: 5800, solveMin: 1400, solveMax: 2400)
    }
}

private func buildExecutionSteps(hand: [Int], tree: ExprNode) throws(EngineError) -> [ExecutionStep] {
    var used = [false, false, false, false]
    var steps: [ExecutionStep] = []
    var nextTileId = 4

    func visit(_ node: ExprNode) throws(EngineError) -> Int {
        switch node {
        case let .leaf(val):
            for i in 0..<4 {
                if !used[i] && hand[i] == val {
                    used[i] = true
                    return i
                }
            }
            throw EngineError(.invalidArgument, message: "Solution leaves do not match hand")
        case let .binary(op, left, right):
            let leftTileId = try visit(left)
            let rightTileId = try visit(right)
            steps.append(ExecutionStep(leftTileId: leftTileId, op: op, rightTileId: rightTileId))
            let id = nextTileId
            nextTileId += 1
            return id
        }
    }

    _ = try visit(tree)
    return steps
}

public func simulateBotDecision(
    seed: UInt64,
    hand rawHand: [Int],
    skillLevel: BotSkillLevel
) throws(EngineError) -> BotDecision {
    let hand = try validateHand(rawHand)
    let solved = try solveHandInternal(hand)
    let analysis = solved.analysis

    guard analysis.solvable,
          let dots = analysis.difficultyDots,
          let preferred = analysis.preferredSolution,
          let preferredTree = solved.preferredTree else {
        return BotDecision(
            willSolve: false,
            claimTimeMs: 0,
            solveDurationMs: 0,
            chosenSolution: nil,
            executionSteps: []
        )
    }

    var rng = SplitMix64(seed: seed)
    let entry = botTableEntry(skill: skillLevel, dots: dots)
    let effectivePct = (analysis.requiresFraction == true) ? entry.fracPct : entry.basePct

    let roll = Int(try rng.nextBelow(100))
    let willSolve = roll < effectivePct
    if !willSolve {
        return BotDecision(
            willSolve: false,
            claimTimeMs: 0,
            solveDurationMs: 0,
            chosenSolution: nil,
            executionSteps: []
        )
    }

    let claimSpan = UInt64(entry.claimMax - entry.claimMin + 1)
    let claimTimeMs = entry.claimMin + Int(try rng.nextBelow(claimSpan))

    let solveSpan = UInt64(entry.solveMax - entry.solveMin + 1)
    let solveDurationMs = entry.solveMin + Int(try rng.nextBelow(solveSpan))

    let isEasyOrMedium = (skillLevel == .easy || skillLevel == .medium)
    let chosenSolution = isEasyOrMedium ? (solved.easyMediumSummary ?? preferred) : preferred
    let chosenTree = isEasyOrMedium ? (solved.easyMediumTree ?? preferredTree) : preferredTree

    let executionSteps = try buildExecutionSteps(hand: hand, tree: chosenTree)

    return BotDecision(
        willSolve: true,
        claimTimeMs: claimTimeMs,
        solveDurationMs: solveDurationMs,
        chosenSolution: chosenSolution,
        executionSteps: executionSteps
    )
}
