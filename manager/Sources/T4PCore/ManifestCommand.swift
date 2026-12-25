import Foundation

/// The command line's way to a game's manifest (`tomb4ever-manifest`, log 1339): what the app does when it adds a game, for
/// people who start games with `run_trle.sh`. A release we know gets the manifest that was worked on; any other game gets one
/// read from its engine program. The options carry the names of tomb4_feature_extractor's, whose place it takes. Unlike that
/// one it asks nothing, and it never replaces a file.
public enum ManifestCommand {
    public static let usage = """
    Writes the manifest (game_mod_config.json) a Tomb Raider 4 custom game needs to run on Tomb4Ever.

      tomb4ever-manifest <game folder> [options]

    The folder is the one with SCRIPT.DAT, or the one above it when that is called Engine. A file that
    is there already is never replaced.

      --name <text>        the game's name       \\
      --authors <text>     its author(s)          | left out, they are taken from the list of known
      --date <dd/mm/yyyy>  its release date       | games or from the folder's name
      --user_dir <name>    its savegame folder   /
      --exe_file <file>    the game's engine, if it is not tomb4.exe
      --furr_syntax <0-3>  how to read a FURR exe: 1 final TREP, 2 early TREP, 3 T4Larson,
                           0 (the default) whichever of them reads the most
      --generate           read the game's files even if it is one Tomb4Ever brings a manifest for
      --out <file>         write to this file instead of into the game's folder
      --help               this text
    """

    public struct Options: Equatable {
        public var folder = ""
        public var name: String?
        public var authors: String?
        public var date: String?
        public var userDirectory: String?
        public var exe: String?
        public var furrSyntax = 0
        public var generate = false
        public var out: String?
        public var help = false

        /// Whether anything was said that only a manifest made here can carry.
        var describes: Bool { [name, authors, date, userDirectory, exe].contains { $0 != nil } || furrSyntax != 0 }
    }

    struct Mistake: Error { var text: String }

    static func parse(_ arguments: [String]) throws -> Options {
        var options = Options()
        var rest = arguments.makeIterator()
        func value(of option: String) throws -> String {
            guard let value = rest.next() else { throw Mistake(text: "\(option) needs a value.") }
            return value
        }
        func take(folder: String) throws {
            guard options.folder.isEmpty else { throw Mistake(text: "One game folder at a time: \"\(options.folder)\" or \"\(folder)\"? A path with spaces needs quotes.") }
            options.folder = folder
        }
        while let argument = rest.next() {
            switch argument {
            case "--help", "-h": options.help = true
            case "--path": try take(folder: value(of: argument))
            case "--name": options.name = try value(of: argument)
            case "--authors": options.authors = try value(of: argument)
            case "--date": options.date = try value(of: argument)
            case "--user_dir":
                let name = try value(of: argument)
                // The engine keeps the savegames in game_data/<this name>/.
                guard !name.isEmpty, !name.contains("/"), !name.hasPrefix(".") else {
                    throw Mistake(text: "--user_dir is the name of a folder, not a path: \"\(name)\" will not do.")
                }
                options.userDirectory = name
            case "--exe_file": options.exe = try value(of: argument)
            case "--furr_syntax":
                let text = try value(of: argument)
                guard let number = Int(text), (0...3).contains(number) else { throw Mistake(text: "--furr_syntax is 0, 1, 2, or 3, not \"\(text)\".") }
                options.furrSyntax = number
            case "--generate": options.generate = true
            case "--out": options.out = try value(of: argument)
            default:
                if argument.hasPrefix("--") { throw Mistake(text: "There is no option \(argument).") }
                try take(folder: argument)
            }
        }
        if options.folder.isEmpty && !options.help { throw Mistake(text: "Which game? Name its folder.") }
        return options
    }

    /// The manifests of known games: the folder `T4P_MANIFESTS` names, or `Resources/manifests` in a folder above the program
    /// (a build in `manager/.build/` finds `manager/Resources/manifests`).
    public static func library(near program: URL, environment: [String: String] = ProcessInfo.processInfo.environment) -> ManifestLibrary? {
        if let path = environment["T4P_MANIFESTS"], !path.isEmpty { return ManifestLibrary(folder: URL(fileURLWithPath: path)) }
        var folder = program.deletingLastPathComponent()
        while folder.path != "/" {
            if let found = ManifestLibrary(folder: folder.appendingPathComponent("Resources/manifests")) { return found }
            folder = folder.deletingLastPathComponent()
        }
        return nil
    }

    /// 0: the manifest is written (or was there already); 1: there is none, and why was said; 2: the call was not understood.
    public static func run(_ arguments: [String], library: ManifestLibrary?, data: DataRoot = DataRoot(),
                           say: (String) -> Void, complain: (String) -> Void) -> Int32 {
        let options: Options
        do { options = try parse(arguments) } catch {
            complain((error as? Mistake)?.text ?? "\(error)")
            complain("tomb4ever-manifest --help lists the options.")
            return 2
        }
        if options.help { say(usage); return 0 }

        let game: GameFolder
        do { game = try GameFolder.resolve(URL(fileURLWithPath: options.folder)) } catch {
            let folder = URL(fileURLWithPath: options.folder)
            let foreign = GameFolder.isFolder(folder) ? GameInspection.foreign(folder) : .nothing
            complain(foreign == .nothing ? "\(error)" : "\(folder.lastPathComponent) is \(foreign)")
            return 1
        }
        if let foreign = GameInspection.problem(with: game) {
            complain("\(game.displayName) is \(foreign)")
            return 1
        }
        let out = options.out.map { URL(fileURLWithPath: $0) }
        let target = out ?? game.root.appendingPathComponent(GameFolder.manifestName)
        if out == nil, game.hasManifest {
            guard let own = GameManifest.read(for: game) else {
                complain("\(target.path) is there, but it is not a manifest the engine can use. Move it away and run this again.")
                return 1
            }
            say("\(own.name) has its manifest already: \(target.path)")
            say("Nothing was changed. To have a new one, move that file away first, or name another file with --out.")
            return 0
        }
        if let out, FileManager.default.fileExists(atPath: out.path) {
            complain("\(out.path) exists already and was not replaced.")
            return 1
        }

        if !options.generate, let known = library?.tuned(for: game) {
            do { try FileManager.default.copyItem(at: known.file, to: target) } catch {
                complain("The manifest could not be written: \(error.localizedDescription)")
                return 1
            }
            say("\(known.entry.name) is a game Tomb4Ever was tested with. It got the manifest made for it: \(target.path)")
            if options.describes { say("What you said about the game was not used. For a manifest of your own, move that file away and add --generate.") }
            return 0
        }

        guard let exe = options.exe ?? GameInspection.engineExecutables(in: game).first else {
            complain("No tomb4.exe (or other engine program) is in \(game.root.path), so no manifest can be made.")
            return 1
        }
        let unit = game.root.lastPathComponent.lowercased() == "engine" ? game.root.deletingLastPathComponent() : game.root
        let guess = Importer.guess(names: [unit.lastPathComponent], game: game, known: library)
        let description = GameDescription(name: options.name ?? guess.description.name, authors: options.authors ?? guess.description.authors,
                                          releaseDate: options.date ?? guess.description.releaseDate)
        let userDirectory = options.userDirectory ?? guess.userDirectory
        do {
            try ManifestGenerator().generate(for: game, exe: exe, description: description, userDirectory: userDirectory,
                                             furrSyntax: options.furrSyntax, out: out)
        } catch {
            complain("\(error)")
            return 1
        }
        say("Made from \(exe): \(target.path)")
        say("  Name:            \(description.name)")
        say("  Authors:         \(description.authors.isEmpty ? "(not known)" : description.authors)")
        say("  Released:        \(description.releaseDate.isEmpty ? "(not known)" : description.releaseDate)")
        say("  Savegame folder: \(userDirectory)")
        let saves = data.savesFolder(userDirectory: userDirectory).deletingLastPathComponent()
        if GameFolder.isFolder(saves) {
            say("Note: \(saves.path) exists already. If it belongs to another game, move the new manifest away and run this again with another name after --user_dir, or the two games will share their savegames.")
        }
        return 0
    }
}
