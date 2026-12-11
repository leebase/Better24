import Foundation

public protocol MonotonicClock: Sendable {
    var now: Duration { get }
    func sleep(for duration: Duration) async throws
    func sleep(until deadline: Duration) async throws
}

public extension MonotonicClock {
    func sleep(until deadline: Duration) async throws {
        let current = now
        if deadline <= current {
            try Task.checkCancellation()
            return
        }
        try await sleep(for: deadline - current)
    }
}

public struct SystemMonotonicClock: MonotonicClock, Sendable {
    private let origin: ContinuousClock.Instant
    private let clock = ContinuousClock()

    public init() {
        self.origin = ContinuousClock.now
    }

    public var now: Duration {
        origin.duration(to: ContinuousClock.now)
    }

    public func sleep(for duration: Duration) async throws {
        if duration <= .zero {
            try Task.checkCancellation()
            return
        }
        try await clock.sleep(for: duration)
    }
}

public final class FakeMonotonicClock: MonotonicClock, @unchecked Sendable {
    private struct Waiter {
        let id: UUID
        let deadline: Duration
        let continuation: CheckedContinuation<Void, Error>
    }

    private let lock = NSLock()
    private var currentNow: Duration
    private var waiters: [Waiter] = []

    public init(initialTime: Duration = .zero) {
        self.currentNow = initialTime
    }

    public var now: Duration {
        lock.withLock { currentNow }
    }

    public func advance(by delta: Duration) {
        precondition(delta >= .zero, "Monotonic clock cannot go backwards")
        let target = lock.withLock { currentNow + delta }
        setNow(target)
    }

    public func setNow(_ target: Duration) {
        let dueWaiters: [Waiter] = lock.withLock {
            if target > currentNow {
                currentNow = target
            }
            var due: [Waiter] = []
            var remaining: [Waiter] = []
            for waiter in waiters {
                if waiter.deadline <= currentNow {
                    due.append(waiter)
                } else {
                    remaining.append(waiter)
                }
            }
            waiters = remaining
            return due
        }
        for waiter in dueWaiters {
            waiter.continuation.resume()
        }
    }

    public func sleep(for duration: Duration) async throws {
        let target = lock.withLock { currentNow + max(duration, .zero) }
        try await sleep(until: target)
    }

    public func sleep(until deadline: Duration) async throws {
        try Task.checkCancellation()
        let shouldReturnImmediately = lock.withLock { deadline <= currentNow }
        if shouldReturnImmediately {
            return
        }

        let id = UUID()
        try await withTaskCancellationHandler {
            try await withCheckedThrowingContinuation { (continuation: CheckedContinuation<Void, Error>) in
                enum Action {
                    case resumeNow
                    case cancelNow
                    case enqueued
                }
                let action: Action = lock.withLock {
                    if Task.isCancelled {
                        return .cancelNow
                    }
                    if deadline <= currentNow {
                        return .resumeNow
                    }
                    waiters.append(Waiter(id: id, deadline: deadline, continuation: continuation))
                    return .enqueued
                }
                switch action {
                case .resumeNow:
                    continuation.resume()
                case .cancelNow:
                    continuation.resume(throwing: CancellationError())
                case .enqueued:
                    break
                }
            }
        } onCancel: {
            let cancelled: Waiter? = lock.withLock {
                guard let idx = waiters.firstIndex(where: { $0.id == id }) else {
                    return nil
                }
                return waiters.remove(at: idx)
            }
            cancelled?.continuation.resume(throwing: CancellationError())
        }
    }

    public var pendingWaiterCount: Int {
        lock.withLock { waiters.count }
    }
}
