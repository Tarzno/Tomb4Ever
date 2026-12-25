import Foundation

/// What the app brings along beside the engine: the start-up pictures and the font over them
/// (`Contents/Resources/splash/NN.jpg`, `Contents/Resources/fonts/`). `T4P_RESOURCES` names
/// another folder with the same two folders in it, for a run outside the bundle.
public enum AppResources {
    public static func folder(bundleURL: URL = Bundle.main.bundleURL,
                              environment: [String: String] = ProcessInfo.processInfo.environment) -> URL {
        if let path = environment["T4P_RESOURCES"], !path.isEmpty { return URL(fileURLWithPath: path).standardizedFileURL }
        return bundleURL.appendingPathComponent("Contents/Resources")
    }

    /// The start-up pictures, in the order of their names.
    public static func splashPictures(in resources: URL) -> [URL] {
        let folder = resources.appendingPathComponent("splash")
        let kinds: Set<String> = ["jpg", "jpeg", "png", "heic"]
        return ((try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil, options: [.skipsHiddenFiles])) ?? [])
            .filter { kinds.contains($0.pathExtension.lowercased()) }
            .sorted { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending }
    }

    /// Which picture to show: any of them by chance, but not the one shown last time.
    public static func pick(count: Int, last: Int?, random: (Range<Int>) -> Int = { Int.random(in: $0) }) -> Int? {
        guard count > 0 else { return nil }
        guard count > 1, let last, (0..<count).contains(last) else { return random(0..<count) }
        let chosen = random(0..<(count - 1))
        return chosen >= last ? chosen + 1 : chosen
    }
}
