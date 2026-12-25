import Foundation

/// Where the engine is, and the folder it must be started in.
///
/// The engine reads `shaders/metal/*.bin` relative to its working directory. In the app bundle
/// the program is `Contents/Helpers/Tomb4Ever Game.app/Contents/MacOS/tomb4ever-cli` and its working directory
/// `Contents/Resources/engine/` (data does not belong beside code in a signed bundle).
///
/// For development and tests two environment variables override the bundle:
///   `T4P_ENGINE`      another engine binary (its own folder becomes the working directory)
///   `T4P_ENGINE_CWD`  another working directory - a folder with `portable.txt` and a `shaders`
///                     link gives the engine its own `config.ini` and `game_data`, away from the
///                     player's (the engine's portable mode).
public struct EngineInstall: Equatable, Sendable {
    public let binary: URL
    public let workingDirectory: URL

    public init(binary: URL, workingDirectory: URL) {
        self.binary = binary
        self.workingDirectory = workingDirectory
    }

    public static let gameAppName = "Tomb4Ever Game.app"
    /// The engine's program file (log 1336; `tomb4plus` before).
    public static let programName = "tomb4ever-cli"
    /// The engine's own bundle identifier, when it runs from its small app.
    public static let gameBundleIdentifier = "io.github.tarzno.Tomb4Ever.game"

    public static func locate(bundleURL: URL = Bundle.main.bundleURL,
                              environment: [String: String] = ProcessInfo.processInfo.environment) -> EngineInstall? {
        let files = FileManager.default
        var binary: URL?
        var directory: URL?
        if let path = environment["T4P_ENGINE"], !path.isEmpty {
            let url = URL(fileURLWithPath: path).standardizedFileURL
            binary = url
            directory = url.deletingLastPathComponent()
        } else {
            let contents = bundleURL.appendingPathComponent("Contents")
            // The engine as a small app of its own (a name and the icon in the Dock, Game Mode); the
            // bare program in Helpers, the layout before log 1288, is taken too.
            let own = contents.appendingPathComponent("Helpers/\(gameAppName)/Contents/MacOS/\(programName)")
            binary = files.isExecutableFile(atPath: own.path) ? own : contents.appendingPathComponent("Helpers/\(programName)")
            directory = contents.appendingPathComponent("Resources/engine")
        }
        if let path = environment["T4P_ENGINE_CWD"], !path.isEmpty {
            directory = URL(fileURLWithPath: path).standardizedFileURL
        }
        guard let binary, let directory, files.isExecutableFile(atPath: binary.path),
              GameFolder.isFolder(directory) else { return nil }
        return EngineInstall(binary: binary, workingDirectory: directory)
    }
}
