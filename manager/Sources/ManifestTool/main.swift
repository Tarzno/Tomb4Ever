import Foundation
import T4PCore

// tomb4ever-manifest: writes a game's game_mod_config.json from the command line. What it does stands in `ManifestCommand`.
let program = (Bundle.main.executableURL ?? URL(fileURLWithPath: CommandLine.arguments[0])).resolvingSymlinksInPath()
exit(ManifestCommand.run(Array(CommandLine.arguments.dropFirst()),
                         library: ManifestCommand.library(near: program),
                         say: { print($0) },
                         complain: { FileHandle.standardError.write(Data(($0 + "\n").utf8)) }))
