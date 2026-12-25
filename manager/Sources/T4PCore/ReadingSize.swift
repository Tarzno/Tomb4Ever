import Foundation

/// How large the app sets the texts that are there to be read - the guide, the licences, a walkthrough, a game's
/// readme - in percent of their usual size. It moves in steps, as in a browser.
public struct ReadingSize: Equatable {
    public static let steps = [85, 100, 115, 130, 150, 175, 200]
    public static let normal = ReadingSize(percent: 100)

    public let percent: Int

    /// The step nearest to a stored number; the usual size when there is none.
    public init(percent: Int?) {
        let wanted = percent ?? 100
        self.percent = Self.steps.min { abs($0 - wanted) < abs($1 - wanted) } ?? 100
    }

    public var larger: ReadingSize { ReadingSize(percent: Self.steps.first { $0 > percent } ?? percent) }
    public var smaller: ReadingSize { ReadingSize(percent: Self.steps.last { $0 < percent } ?? percent) }
    public var isLargest: Bool { percent == Self.steps.last }
    public var isSmallest: Bool { percent == Self.steps.first }
    public var scale: Double { Double(percent) / 100 }
}
