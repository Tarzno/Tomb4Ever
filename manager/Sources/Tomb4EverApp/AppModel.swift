import AppKit
import SwiftUI
import T4PCore
import UniformTypeIdentifiers

/// What the command line asked for. The app is driven this way in tests, where nobody clicks:
///   --add <folder>       add the games found under this folder to the library (may be repeated)
///   --import <path>      import a folder or an archive, without the sheet (may be repeated), with
///     --import-mode link|copy|move    what happens to a folder (default link; an archive is always unpacked)
///     --import-name / --import-authors / --import-date <text>   the description of a game whose manifest is made
///   --import-show <path> open the import sheet on this folder or archive and leave it open
///     --import-confirm   ... and press its Add button (the path the window takes, on a background queue)
///   --set-info <text>    change the description of the first game whose title or folder contains the text,
///     with --info-name / --info-authors / --info-date <text> (what is not given stays)
///   --make-manifest <text>   make the manifest of that game (one that has none), with the --import-* description
///   --remove-show <text> / --edit-show <text>   open the removal sheet / the info sheet for that game and leave it open
///   --remove <text>      remove that game from the library, with
///     --remove-files     its folder to the Trash (only a folder the manager brought)
///     --remove-saves     its savegames to the Trash
///   --settings-show <tab>    open the settings window on general | display | videos | slideshow | claude | folders
///   --set-setting <key>=<value>   change a setting as the window would (may be repeated):
///     resolution=1920x1080  windowed=true|false  filter=…  bump=…  volumetric=…  narration=1|2|3
///     ffmpeg=auto|<program>  splash=on|off  import-mode=link|copy|move
///     games-folder=<folder>|default  saves-folder=<folder>|default  ask=on|off  ask-model=opus|sonnet
///   --saves-move / --saves-leave   the answer when a new savegame folder is chosen and the present one
///                        holds savegames (without either the question stays open)
///   --splash <n>         show the start-up picture number n (0: one by chance), whatever the setting says;
///                        without it a run with any option, or one that takes a picture, shows none
///   --splash-dismiss <seconds>   close it after that time, as a click would
///   --trle-show <text>   open the trle.net sheet for that game and ask the site for its title
///     --trle-query <text>   ... then ask for this text (a title, a level number, an address) instead
///     --trle-confirm        ... and press Link on the best match
///   --trle-unlink <text> forget that game's link
///   --narration-game <0-3>   the narration font of the selected game (0 = as in the settings)
///   --document-show <n>  open the n-th document of the selected game
///   --report <file.zip>  write the problem report of the selected game
///   --info-tab <name>    show this part of the info pane: progress | hints | about | pictures | notes
///   --hints-tell <n>     in the hints, tell the first n shut doors to the end and open every list
///   --walk-show          open the walkthrough window at the hints' level (fetches the page when it is not kept)
///   --ask <question>     ask Claude this about the hints' level, as the field in the Hints part would (may be
///                        repeated: one after the other). `T4P_CLAUDE` names a stand-in for the program.
///   --sheet-cancel <seconds>   close whatever sheet is open after that time, as its Cancel or Close button would
///   --save-select <slots>    select these savegames of the selected game ("3" or "0,2,5")
///   --play-save <slot>   start the selected game from this savegame;  --continue  from its newest
///   --save-duplicate <slot>  copy that savegame to the lowest free slot
///   --save-trash <slots> move these savegames to the Trash;  --save-trash-show <slots>  only ask
///   --save-export <folder>   copy the selected savegames (all, when none is selected) to this folder
///   --save-import <path>     copy the savegames of this folder (or this file) into free slots
///   --backup-now         make a backup of the selected game's savegames that is kept
///   --backups-show       open the backups sheet;  --backup-choose <n>  with its n-th backup (1 = newest)
///   --backup-restore <slots|all|differing>   ... and put these savegames back from it
///   --mark-completed <text>  mark every game whose folder path contains the text as completed
///   --mark-not-completed <text>   take that mark off again
///   --select <text>      select the first game whose title or folder contains the text
///   --play-selected      start the selected game
///   --play <folder>      start the game in this folder without the library
///   --exit-with-game     quit when the game ends, with the engine's exit status
///   --watchdog <seconds> end the game this app started after that time and quit with status 142
struct LaunchOptions {
    var add: [String] = []
    var imports: [String] = []
    var importMode: ImportMode?
    var importName: String?
    var importAuthors: String?
    var importDate: String?
    var importShow: String?
    var importConfirm = false
    var setInfo: String?
    var infoName: String?
    var infoAuthors: String?
    var infoDate: String?
    var makeManifest: String?
    var remove: [String] = []
    var removeShow: String?
    var editShow: String?
    var removeFiles = false
    var removeSaves = false
    var settingsShow: SettingsTab?
    var setSettings: [String] = []
    var savesAnswer: Bool?
    var splash: Int?
    var splashDismiss: Double?
    var trleShow: String?
    var trleQuery: String?
    var trleConfirm = false
    var trleUnlink: String?
    var narrationGame: Int?
    var documentShow: Int?
    var report: String?
    var infoTab: String?
    var hintsTell: Int?
    var walkShow = false
    var ask: [String] = []
    var sheetCancel: Double?
    var saveSelect: [Int] = []
    var playSave: Int?
    var continueGame = false
    var saveDuplicate: Int?
    /// The supplies sheet for this slot; counts to set in it ("key=count,..."); and save the changed copy.
    var suppliesShow: Int?
    var suppliesSet: String?
    var suppliesApply = false
    var saveTrash: [Int] = []
    var saveTrashShow: [Int] = []
    var saveExport: String?
    var saveImport: String?
    var backupNow = false
    var backupsShow = false
    var backupChoose: Int?
    var backupRestore: String?
    var markCompleted: [String] = []
    var markNotCompleted: [String] = []
    var select: String?
    /// The order of the game list for this run (a SortKey's name).
    var sort: String?
    var playSelected = false
    var play: String?
    var exitWithGame = false
    var watchdog: Double?
    /// Test clicks the app gives itself, in order (`TestClick`).
    var clicks: [String] = []
    /// Open the Help window at this section / the License window at this part, for a picture.
    var helpShow: Int?
    /// "all", "game" or "idle": start the slideshow one second after the start; end it after so many seconds.
    var slideshow: String?
    var slideshowEnd: Double?
    var pictureTrash: String?
    var helpQuery: String?
    var textSize: Int?
    var licenseShow: String?
    var aboutShow = false

    /// Nobody asked for anything: an ordinary start by the player.
    let plain: Bool

    init(arguments: [String] = CommandLine.arguments) {
        plain = arguments.count <= 1
        var rest = arguments.dropFirst().makeIterator()
        while let argument = rest.next() {
            switch argument {
            case "--add": if let folder = rest.next() { add.append(folder) }
            case "--import": if let path = rest.next() { imports.append(path) }
            case "--import-mode": importMode = rest.next().flatMap(ImportMode.init)
            case "--import-name": importName = rest.next()
            case "--import-authors": importAuthors = rest.next()
            case "--import-date": importDate = rest.next()
            case "--import-show": importShow = rest.next()
            case "--import-confirm": importConfirm = true
            case "--set-info": setInfo = rest.next()
            case "--info-name": infoName = rest.next()
            case "--info-authors": infoAuthors = rest.next()
            case "--info-date": infoDate = rest.next()
            case "--make-manifest": makeManifest = rest.next()
            case "--remove": if let text = rest.next() { remove.append(text) }
            case "--remove-show": removeShow = rest.next()
            case "--edit-show": editShow = rest.next()
            case "--remove-files": removeFiles = true
            case "--remove-saves": removeSaves = true
            case "--settings-show": settingsShow = rest.next().flatMap(SettingsTab.init)
            case "--set-setting": if let text = rest.next() { setSettings.append(text) }
            case "--saves-move": savesAnswer = true
            case "--saves-leave": savesAnswer = false
            case "--splash": splash = rest.next().flatMap(Int.init) ?? 0
            case "--splash-dismiss": splashDismiss = rest.next().flatMap(Double.init)
            case "--trle-show": trleShow = rest.next()
            case "--trle-query": trleQuery = rest.next()
            case "--trle-confirm": trleConfirm = true
            case "--trle-unlink": trleUnlink = rest.next()
            case "--narration-game": narrationGame = rest.next().flatMap(Int.init)
            case "--document-show": documentShow = rest.next().flatMap(Int.init)
            case "--report": report = rest.next()
            case "--info-tab": infoTab = rest.next()
            case "--hints-tell": hintsTell = rest.next().flatMap(Int.init)
            case "--walk-show": walkShow = true
            case "--ask": if let text = rest.next() { ask.append(text) }
            case "--sheet-cancel": sheetCancel = rest.next().flatMap(Double.init)
            case "--save-select": saveSelect = Self.slots(rest.next())
            case "--play-save": playSave = rest.next().flatMap(Int.init)
            case "--continue": continueGame = true
            case "--save-duplicate": saveDuplicate = rest.next().flatMap(Int.init)
            case "--supplies-show": suppliesShow = rest.next().flatMap(Int.init)
            case "--supplies-set": suppliesSet = rest.next()
            case "--supplies-apply": suppliesApply = true
            case "--save-trash": saveTrash = Self.slots(rest.next())
            case "--save-trash-show": saveTrashShow = Self.slots(rest.next())
            case "--save-export": saveExport = rest.next()
            case "--save-import": saveImport = rest.next()
            case "--backup-now": backupNow = true
            case "--backups-show": backupsShow = true
            case "--backup-choose": backupChoose = rest.next().flatMap(Int.init)
            case "--backup-restore": backupRestore = rest.next()
            case "--mark-completed": if let text = rest.next() { markCompleted.append(text) }
            case "--mark-not-completed": if let text = rest.next() { markNotCompleted.append(text) }
            case "--select": select = rest.next()
            case "--sort": sort = rest.next()
            case "--play-selected": playSelected = true
            case "--play": play = rest.next()
            case "--exit-with-game": exitWithGame = true
            case "--watchdog": watchdog = rest.next().flatMap(Double.init)
            case "--click": if let label = rest.next() { clicks.append(label) }
            case "--slideshow": slideshow = rest.next()
            case "--slideshow-end": slideshowEnd = rest.next().flatMap(Double.init)
            case "--picture-trash": pictureTrash = rest.next()
            case "--help-show": helpShow = rest.next().flatMap(Int.init) ?? 0
            case "--help-query": helpQuery = rest.next()
            case "--text-size": textSize = rest.next().flatMap(Int.init)
            case "--license-show": licenseShow = rest.next() ?? "license"
            case "--about-show": aboutShow = true
            default: break
            }
        }
    }

    /// "0,2,5" as slot numbers.
    static func slots(_ text: String?) -> [Int] {
        (text ?? "").split(separator: ",").compactMap { Int($0.trimmingCharacters(in: .whitespaces)) }
    }
}

enum SortKey: String, CaseIterable, Identifiable {
    case title, author, lastPlayed, newestSave, rating, added

    var id: String { rawValue }

    var label: String {
        switch self {
        case .title: return "Title"
        case .author: return "Author"
        case .lastPlayed: return "Last Played"
        case .newestSave: return "Newest Savegame"
        case .rating: return "Rating on trle.net"
        case .added: return "Date Added"
        }
    }
}

/// What went wrong with a run, for the alert that offers the log.
struct RunFailure: Identifiable {
    let id = UUID()
    let title: String
    let text: String
    let log: URL
}

/// The import sheet: what was dropped, what was found in it, and how far the import is.
struct ImportSession: Identifiable {
    enum Phase: Equatable {
        /// Looking into folders, unpacking archives.
        case reading(String)
        /// The player decides.
        case choosing
        case working(String)
        /// Done, with something to tell.
        case done
    }

    let id = UUID()
    var phase: Phase
    var inspections: [ImportInspection] = []
    var mode: ImportMode
    var outcomes: [ImportOutcome] = []
    /// Set when the sheet makes the manifest of a game that is in the library already.
    var existing: UUID?
    var dateProblem: String?

    var candidates: [ImportCandidate] { inspections.flatMap(\.candidates) }
    var refusals: [String] { inspections.flatMap(\.refusals) }
    /// A folder was dropped (not only archives): the player chooses what happens to it.
    var offersMode: Bool { existing == nil && inspections.contains { !$0.isArchive && !$0.candidates.isEmpty } }
    var hasArchive: Bool { inspections.contains { $0.isArchive && !$0.candidates.isEmpty } }
}

/// The sheet that changes a game's description.
struct EditSession: Identifiable {
    let id: UUID          // the game's
    var name: String
    var authors: String
    var date: String
    var problem: String?
}

@MainActor
final class AppModel: ObservableObject {
    static let shared = AppModel()

    @Published private(set) var games: [LibraryGame] = []
    @Published var selection: Set<UUID> = [] {
        // The savegames selected were another game's.
        didSet { if selection != oldValue && !saveSelection.isEmpty { saveSelection = [] } }
    }
    @Published var search = ""
    @Published var sort: SortKey {
        didSet { Self.defaults.set(sort.rawValue, forKey: Self.sortKey) }
    }
    @Published private(set) var runningID: UUID?
    /// One line under the list: what the last action did.
    @Published var notice: String?
    @Published var failure: RunFailure?
    @Published var removalPending: Set<UUID> = []
    @Published private(set) var removalScope: RemovalScope?
    @Published var removalTrashesFolders = false
    @Published var removalTrashesData = false
    @Published var importSession: ImportSession?
    @Published var editing: EditSession?
    /// What an import said that the player should read (shown as an alert when no sheet is open).
    @Published var message: String?
    @Published var importMode: ImportMode {
        didSet { Self.defaults.set(importMode.rawValue, forKey: Self.importModeKey) }
    }
    @Published var gamesFolder: URL

    // The settings window.
    @Published var settingsTab: SettingsTab = .general
    /// Counted up to ask the library window to open the settings window (only a view can).
    @Published var settingsRequest = 0
    @Published var showSplash: Bool {
        didSet { Self.defaults.set(showSplash, forKey: Self.showSplashKey) }
    }
    /// How large the guide, the licences, a walkthrough and a readme are set.
    @Published var readingSize: ReadingSize {
        didSet {
            Self.defaults.set(readingSize.percent, forKey: "readingSize")
            if TestClick.enabled { print("MANAGER_TEXT: \(readingSize.percent)%") }
        }
    }
    /// The window in front is one of those (`MenuKeys.watchWindows`).
    @Published var readingInFront = false
    // The slideshow's settings (the app's own).
    @Published var slideshowSeconds: Double {
        didSet { Self.defaults.set(slideshowSeconds, forKey: "slideshowSeconds") }
    }
    @Published var slideshowShuffle: Bool {
        didSet { Self.defaults.set(slideshowShuffle, forKey: "slideshowShuffle") }
    }
    @Published var slideshowMusic: Bool {
        didSet { Self.defaults.set(slideshowMusic, forKey: "slideshowMusic") }
    }
    @Published var musicFolder: URL? {
        didSet { Self.defaults.set(musicFolder?.path, forKey: "musicFolder") }
    }
    /// 0 = the slideshow never starts by itself.
    @Published var slideshowIdleMinutes: Int {
        didSet { Self.defaults.set(slideshowIdleMinutes, forKey: "slideshowIdleMinutes") }
    }
    /// Counted up when pictures were added or removed, so the views read the folders again.
    @Published var picturesChanged = 0

    /// What the settings say under the music folder.
    var musicNote: String {
        guard let folder = musicFolder else { return "Choose a folder with sound files (MP3, M4A, WAV, AIFF, FLAC) and a slideshow plays them, in a new order each time." }
        let count = SlideshowMusic.tracks(in: folder).count
        if !GameFolder.isFolder(folder) { return "This folder is not there now - a slideshow runs without music." }
        return count == 0 ? "No sound files in this folder (MP3, M4A, WAV, AIFF, FLAC)." : count == 1 ? "1 piece of music." : "\(count) pieces of music."
    }
    /// What `config.ini` says now; changed through `changeEngine`.
    @Published var engineSettings: EngineSettings
    @Published var savesFolder: URL
    @Published var savesFolderProblem: String?
    @Published var savesFolderRequest: SaveRelocation.Plan?
    @Published var savesFolderBusy = false
    @Published var ffmpeg: FFmpegInfo?
    /// What the last choice of an FFmpeg came to, until the next one.
    @Published var ffmpegResult: String?
    @Published var settingsMessage: String?
    /// A game the list should scroll to (one just added, or chosen from outside the list).
    @Published var reveal: UUID?

    // The info pane.
    @Published var info: [UUID: GameInfo] = [:]
    /// Counted up with every reading of a game's info (a test waits for it).
    @Published var infoLoaded = 0
    @Published var infoTab: InfoTab = .progress
    @Published var trleSession: TRLESession?
    @Published var trleBusy: Set<UUID> = []
    @Published var documentShown: DocumentSession?
    /// Counted up when a game's narration font is set, so the picker reads the file again.
    @Published var narrationChanged = 0
    let notes = GameNotes.load(resources: AppResources.folder())

    // The savegames.
    /// The slots selected in the savegame table of the game shown.
    @Published var saveSelection: Set<Int> = []
    /// The savegames the player is asked about before they go to the Trash.
    @Published var saveTrashPending: SaveTrashRequest?
    @Published var backupSession: BackupSession?
    /// The supplies sheet (the savegame editor).
    @Published var supplySession: SupplySession?

    // The hints: what each game's level was read as, the level chosen in the pane, the walkthrough window.
    @Published var hintSessions: [UUID: HintSession] = [:]
    @Published var hintLevel: [UUID: Int] = [:]
    @Published var walkSession: WalkSession?
    @Published var walkBusy: Set<UUID> = []
    @Published var walkProblem: [UUID: String] = [:]

    // Asking Claude about a level (AppModel+Ask): off until the player turns it on.
    @Published var askOn: Bool {
        didSet { Self.defaults.set(askOn, forKey: "askClaude") }
    }
    @Published var askModel: ClaudeCode.Model {
        didSet { Self.defaults.set(askModel.rawValue, forKey: "askModel") }
    }
    @Published var claude: ClaudeCode?
    /// What was asked about each game in this run of the app, the oldest first.
    @Published var askTurns: [UUID: [AskTurn]] = [:]
    @Published var askText: [UUID: String] = [:]
    /// The question on its way: one at a time.
    @Published var askRun: AskRun?
    /// The line to the running game, when it may ask (AppModel+AskInGame.swift), and the moment it is held at.
    var askLink: AskLink?
    var askPause: AskLink.Pause?

    let options = LaunchOptions()
    let engine = EngineInstall.locate()
    let root = DataRoot()
    let library: Library
    /// A window to open, by its scene's id ("help", "license"): the main window does it and clears this.
    @Published var windowRequest: String?
    /// The section the Help window shows (0 = the introduction), and the License window's part.
    @Published var helpSection: Int? = 0
    @Published var licenseTab = LicenseTab.license
    /// The games' levels as the engine last read them, for the signs in the game list.
    var levelCache = LevelCache()
    private var readingLevels = false
    /// Folders the engine could not answer for: not asked again in this run of the app.
    private var levelsFailed: Set<String> = []
    private var mapsFailed: Set<String> = []
    private var run: EngineRun?
    private var stopRequested = false
    private var runningName = ""
    let manifests = ManifestLibrary.locate()
    let generator = ManifestGenerator.locate()
    /// The app's settings - or, in a test run (one with a data root of its own), settings of its own,
    /// so that a test leaves the player's choices alone.
    static let defaults: UserDefaults = {
        if ProcessInfo.processInfo.environment["T4P_DATA_ROOT"]?.isEmpty == false,
           let own = UserDefaults(suiteName: "io.github.tarzno.Tomb4Ever.test") { return own }
        return .standard
    }()
    private static let sortKey = "librarySort"
    private static let importModeKey = "importMode"
    static let gamesFolderKey = "gamesFolder"
    static let showSplashKey = "showSplash"

    private var importer: Importer {
        Importer(library: library, gamesFolder: gamesFolder, manifests: manifests, generator: generator, engine: engine)
    }

    init() {
        sort = Self.defaults.string(forKey: Self.sortKey).flatMap(SortKey.init) ?? .title
        importMode = Self.defaults.string(forKey: Self.importModeKey).flatMap(ImportMode.init) ?? .link
        gamesFolder = root.gamesFolder(chosen: Self.defaults.string(forKey: Self.gamesFolderKey))
        showSplash = Self.defaults.object(forKey: Self.showSplashKey) as? Bool ?? true
        readingSize = ReadingSize(percent: Self.defaults.object(forKey: "readingSize") as? Int)
        slideshowSeconds = Self.defaults.object(forKey: "slideshowSeconds") as? Double ?? 6
        slideshowShuffle = Self.defaults.object(forKey: "slideshowShuffle") as? Bool ?? true
        slideshowMusic = Self.defaults.object(forKey: "slideshowMusic") as? Bool ?? true
        musicFolder = Self.defaults.string(forKey: "musicFolder").map { URL(fileURLWithPath: $0) }
        slideshowIdleMinutes = Self.defaults.object(forKey: "slideshowIdleMinutes") as? Int ?? 0
        askOn = Self.defaults.bool(forKey: "askClaude")
        askModel = Self.defaults.string(forKey: "askModel").flatMap(ClaudeCode.Model.init) ?? .opus
        claude = ClaudeCode.locate()
        engineSettings = (try? root.engineSettings()) ?? EngineSettings(ini: IniFile())
        savesFolder = root.gameData
        savesFolderProblem = root.gameDataProblem
        library = Library(root: root)
        levelCache = LevelCache.read(root: root)
        if let aside = library.setAside {
            notice = "The library file could not be read. It was kept as \(aside.lastPathComponent); the library starts empty."
        } else if engine == nil {
            notice = "The engine is missing from this copy of the app."
        }
        refresh()
    }

    // MARK: the list

    /// Reads every game's folder, manifest and saves again.
    func refresh() {
        // An import at work changes the library on another thread; it refreshes when it is done.
        if case .working = importSession?.phase { return }
        TestClick.trace("refresh")
        picturesChanged += 1   // pictures taken while the app was in the background
        reloadSettings()   // the engine writes config.ini too, and it names the savegame folder
        games = readGames()
        markEndedGames()
        readMissingLevels()
        selection = selection.filter { id in games.contains { $0.id == id } }
        if let game = selected {
            loadInfo(game)
            let slots = Set(game.saves.map(\.slot))
            if !saveSelection.isSubset(of: slots) { saveSelection.formIntersection(slots) }
        } else if !saveSelection.isEmpty {
            saveSelection = []
        }
    }

    /// A game played to its end since the last look gets its mark.
    private func markEndedGames() {
        guard adoptJournalCompletions() else { return }
        saveLibrary()
        games = readGames()
    }

    /// The library's games, each with its levels where the engine has read them before.
    func readGames() -> [LibraryGame] {
        library.games().map { game in
            var game = game
            if let folder = game.folder {
                game.levels = levelCache.levels(of: folder)
                game.map = levelCache.map(of: folder)
                game.readSaveNames(codePage: levelCache.codePage(of: folder))
            }
            return game
        }
    }

    /// Levels the engine has just read for one game: kept, and the game list follows when they are new.
    func keepLevels(_ levels: [EngineInfo.Level], codePage: Int?, of folder: GameFolder) {
        guard levelCache.keep(levels, codePage: codePage, of: folder) else { return }
        levelCache.write(root: root)
        games = readGames()
    }

    /// Asks the engine, in the background and one game after another, for the levels of every game whose
    /// levels are not known yet (a new game, a script that changed). The game list's signs follow.
    func readMissingLevels() {
        guard let engine, !readingLevels else { return }
        let wanted = games.compactMap { game -> GameFolder? in
            guard game.levels == nil, let folder = game.folder, folder.hasManifest, !levelsFailed.contains(folder.root.path) else { return nil }
            return folder
        }
        guard !wanted.isEmpty else {
            readMissingMaps()
            return
        }
        readingLevels = true
        DispatchQueue.global(qos: .utility).async {
            var read: [(GameFolder, EngineInfo?)] = []
            for folder in wanted { read.append((folder, try? EngineInfo.read(folder, install: engine))) }
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    var changed = false
                    for (folder, info) in read {
                        if let info { changed = self.levelCache.keep(info.levels, codePage: info.codePage, of: folder) || changed }
                        else { self.levelsFailed.insert(folder.root.path) }
                    }
                    self.readingLevels = false
                    if changed {
                        self.levelCache.write(root: self.root)
                        self.games = self.readGames()
                    }
                    self.readMissingMaps()
                }
            }
        }
    }

    /// The map (`LevelMap`) of this game is needed and can be had, and is not known yet: a game in progress - its
    /// levels and its end go by it -, or a completed one whose journal may tell the day of its end.
    func wantsMap(_ game: LibraryGame) -> Bool {
        guard engine != nil, game.map == nil, let folder = game.folder, folder.hasManifest,
              !levelsFailed.contains(folder.root.path), !mapsFailed.contains(folder.root.path) else { return false }
        return game.status == .inProgress || (game.status == .completed && game.progress.lastTitleFinish != nil)
    }

    /// Asks the engine for the maps that are wanted. Once per game, some seconds; not while a game runs.
    func readMissingMaps() {
        guard let engine, !readingLevels, !isRunning else { return }
        let wanted = games.compactMap { game -> (GameFolder, [EngineInfo.Level])? in
            guard wantsMap(game), let levels = game.levels, let folder = game.folder else { return nil }
            return (folder, levels)
        }
        guard let (folder, levels) = wanted.first else { return }
        readingLevels = true
        DispatchQueue.global(qos: .utility).async {
            let map = LevelMap.read(folder, levels: levels, install: engine)
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    self.readingLevels = false
                    if let map, self.levelCache.keepMap(map, of: folder) {
                        self.levelCache.write(root: self.root)
                        self.games = self.readGames()
                    } else {
                        self.mapsFailed.insert(folder.root.path)
                    }
                    self.markEndedGames()
                    self.readMissingLevels()   // the next game
                }
            }
        }
    }

    var visibleGames: [LibraryGame] {
        let wanted = search.trimmingCharacters(in: .whitespaces)
        let shown = wanted.isEmpty ? games : games.filter {
            $0.title.localizedStandardContains(wanted) || $0.authors.localizedStandardContains(wanted)
        }
        func byTitle(_ a: LibraryGame, _ b: LibraryGame) -> Bool {
            a.title.localizedStandardCompare(b.title) == .orderedAscending
        }
        switch sort {
        case .title:
            return shown.sorted(by: byTitle)
        case .author:
            return shown.sorted {
                let order = $0.authors.localizedStandardCompare($1.authors)
                return order == .orderedSame ? byTitle($0, $1) : order == .orderedAscending
            }
        case .lastPlayed:
            return shown.sorted {
                let a = $0.lastActivity ?? .distantPast, b = $1.lastActivity ?? .distantPast
                return a == b ? byTitle($0, $1) : a > b
            }
        case .newestSave:
            // Games without a savegame come last, by title.
            return shown.sorted {
                let a = $0.newestSave ?? .distantPast, b = $1.newestSave ?? .distantPast
                return a == b ? byTitle($0, $1) : a > b
            }
        case .rating:
            // The best first; games that are not linked to trle.net, or have no rating there, come last.
            return shown.sorted {
                let a = $0.entry.trle?.rating ?? -1, b = $1.entry.trle?.rating ?? -1
                return a == b ? byTitle($0, $1) : a > b
            }
        case .added:
            return shown.sorted { $0.entry.added == $1.entry.added ? byTitle($0, $1) : $0.entry.added > $1.entry.added }
        }
    }

    /// What a row says of the order the list is in, for the two orders a row does not show otherwise.
    func sortDetail(_ game: LibraryGame) -> String? {
        switch sort {
        case .rating: return game.entry.trle?.rating.map { String(format: "%.2f", $0) }
        case .newestSave: return game.newestSave.map { $0.formatted(date: .numeric, time: .omitted) }
        default: return nil
        }
    }

    /// The game the right-hand side shows: the selection, when it is exactly one.
    var selected: LibraryGame? {
        guard selection.count == 1, let id = selection.first else { return nil }
        return games.first { $0.id == id }
    }

    func game(_ id: UUID) -> LibraryGame? { games.first { $0.id == id } }

    func saveLibrary() {
        do {
            try library.save()
        } catch {
            notice = "The library could not be saved: \(error.localizedDescription)"
        }
    }

    // MARK: adding and removing

    func chooseGamesToAdd() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = true
        panel.allowedContentTypes = Archive.extensions.sorted().compactMap { UTType(filenameExtension: $0) }
        panel.allowsMultipleSelection = true
        panel.prompt = "Add"
        panel.message = "Choose a game's folder, a folder that holds several games, or a downloaded archive (.zip, .7z, .rar)."
        if panel.runModal() == .OK {
            beginImport(panel.urls)
        }
    }

    /// What can be dropped on the list: folders and archives.
    func accepts(_ url: URL) -> Bool {
        GameFolder.isFolder(url) || Archive.isArchive(url)
    }

    /// Adds every game found under the folders, where it lies - without asking (the command line's --add).
    func add(folders: [URL]) {
        var added: [UUID] = [], known = 0, bare = 0, empty: [String] = []
        for folder in folders {
            let found = Library.scan(folder)
            if found.isEmpty { empty.append(folder.lastPathComponent) }
            for game in found {
                if library.add(game) {
                    if let entry = library.entries.last { added.append(entry.id) }
                    if !game.hasManifest { bare += 1 }
                } else {
                    known += 1
                }
            }
        }
        if !added.isEmpty { saveLibrary() }
        refresh()
        if added.count == 1 {
            selection = Set(added)
            reveal = added[0]
        }

        var parts: [String] = []
        if !added.isEmpty { parts.append("Added \(added.count) \(added.count == 1 ? "game" : "games").") }
        if known > 0 { parts.append("\(known) \(known == 1 ? "was" : "were") in the library already.") }
        if bare > 0 { parts.append("\(bare) \(bare == 1 ? "has" : "have") no manifest yet and cannot be started.") }
        if !empty.isEmpty { parts.append("No game found in \(empty.joined(separator: ", ")).") }
        notice = parts.isEmpty ? nil : parts.joined(separator: " ")
    }

    // MARK: importing

    /// Looks into what was dropped or chosen (archives are unpacked for that) and opens the sheet.
    func beginImport(_ urls: [URL]) {
        guard importSession == nil, !urls.isEmpty else { return }
        let names = urls.map(\.lastPathComponent).joined(separator: ", ")
        var session = ImportSession(phase: .reading("Looking into \(names)…"), mode: importMode)
        let id = session.id
        importSession = session
        let importer = self.importer
        DispatchQueue.global(qos: .userInitiated).async {
            let inspections = urls.map { importer.inspect($0) }
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    guard self.importSession?.id == id else {
                        inspections.forEach { importer.discard($0) }   // cancelled meanwhile
                        return
                    }
                    session.inspections = inspections
                    session.phase = .choosing
                    if session.candidates.isEmpty {
                        // Nothing to choose: say why, and be done.
                        inspections.forEach { importer.discard($0) }
                        self.importSession = nil
                        self.message = session.refusals.joined(separator: "\n\n")
                    } else {
                        self.importSession = session
                        if self.options.importConfirm {
                            if let mode = self.options.importMode { self.importSession?.mode = mode }
                            self.confirmImport()
                        }
                    }
                }
            }
        }
    }

    /// The sheet for a game that is in the library without a manifest.
    func beginManifest(for game: LibraryGame) {
        guard importSession == nil, let folder = game.folder, !folder.hasManifest else { return }
        let candidate = importer.candidate(forExisting: folder)
        let inspection = ImportInspection(source: folder.root, isArchive: false, staging: nil, scanned: folder.root,
                                          candidates: [candidate], refusals: [])
        importSession = ImportSession(phase: .choosing, inspections: [inspection], mode: .link, existing: game.id)
    }

    func cancelImport() {
        guard let session = importSession else { return }
        if case .working = session.phase { return }
        importSession = nil
        let importer = self.importer
        DispatchQueue.global(qos: .utility).async {
            session.inspections.forEach { importer.discard($0) }
        }
    }

    /// The Add button of the sheet.
    func confirmImport() {
        guard var session = importSession, session.phase == .choosing else { return }
        // The dates as the manifests write them.
        for i in session.inspections.indices {
            for j in session.inspections[i].candidates.indices where session.inspections[i].candidates[j].makesManifest
                && session.inspections[i].candidates[j].include {
                let typed = session.inspections[i].candidates[j].description.releaseDate
                guard let date = GameDescription.normalDate(typed) else {
                    session.dateProblem = "“\(typed)” is not a date. Write it as day/month/year, or leave it empty."
                    importSession = session
                    return
                }
                session.inspections[i].candidates[j].description.releaseDate = date
            }
        }
        session.dateProblem = nil
        session.phase = .working("Adding…")
        importSession = session
        if session.existing == nil { importMode = session.mode }

        let importer = self.importer
        let id = session.id
        let report: (String) -> Void = { text in
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    if self.importSession?.id == id { self.importSession?.phase = .working(text) }
                }
            }
        }
        DispatchQueue.global(qos: .userInitiated).async {
            var outcomes: [ImportOutcome] = []
            if session.existing != nil, let candidate = session.candidates.first {
                var game = candidate.game
                var notes = importer.makeManifest(for: &game, candidate: candidate, progress: report)
                if game.hasManifest { notes += importer.check(game) }
                outcomes = [ImportOutcome(title: candidate.description.name, entry: session.existing, notes: notes)]
            } else {
                for inspection in session.inspections {
                    outcomes += importer.perform(inspection, mode: session.mode, progress: report)
                }
            }
            DispatchQueue.main.async {
                MainActor.assumeIsolated { self.importFinished(id: id, outcomes: outcomes) }
            }
        }
    }

    private func importFinished(id: UUID, outcomes: [ImportOutcome]) {
        guard var session = importSession, session.id == id else { return }
        session.outcomes = outcomes
        session.phase = .done
        importSession = session   // no longer "working": refresh reads the library again
        refresh()
        let added = outcomes.compactMap(\.entry)
        if added.count == 1 {
            selection = Set(added)
            reveal = added[0]
        }
        notice = Self.summary(of: outcomes, makingManifest: session.existing != nil)
        // Nothing to read: the sheet closes by itself.
        if outcomes.allSatisfy({ $0.notes.isEmpty }) && session.refusals.isEmpty {
            importSession = nil
        }
    }

    static func summary(of outcomes: [ImportOutcome], makingManifest: Bool) -> String {
        if makingManifest {
            return outcomes.first?.notes.isEmpty == true ? "The manifest of \(outcomes[0].title) was made." : "No manifest could be made."
        }
        let added = outcomes.filter { $0.entry != nil }.count
        let noted = outcomes.filter { !$0.notes.isEmpty }.count
        var parts = [added == 1 ? "Added \(outcomes.first { $0.entry != nil }?.title ?? "1 game")." : "Added \(added) games."]
        if noted > 0 { parts.append("\(noted) with a remark.") }
        return parts.joined(separator: " ")
    }

    /// Lets the player choose another games folder (where copies, moved folders and unpacked archives go).
    func chooseGamesFolder() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.canCreateDirectories = true
        panel.directoryURL = gamesFolder
        panel.prompt = "Choose"
        panel.message = "The folder for games that are copied, moved or unpacked by Tomb4Ever."
        if panel.runModal() == .OK, let url = panel.url { setGamesFolder(url) }
    }

    // MARK: the description

    func beginEdit(_ game: LibraryGame) {
        guard let manifest = game.manifest else { return }
        editing = EditSession(id: game.id, name: manifest.name, authors: manifest.authors, date: manifest.releaseDate)
    }

    /// Writes the sheet's values into the game's manifest. False (with the reason in the sheet) when it cannot.
    @discardableResult
    func saveEdit() -> Bool {
        guard var session = editing, let game = game(session.id), let folder = game.folder,
              let file = GameFolder.entry(named: GameFolder.manifestName, in: folder.root) else { return false }
        guard let date = GameDescription.normalDate(session.date) else {
            session.problem = "“\(session.date)” is not a date. Write it as day/month/year, or leave it empty."
            editing = session
            return false
        }
        let name = session.name.trimmingCharacters(in: .whitespaces)
        guard !name.isEmpty else {
            session.problem = "The game needs a name."
            editing = session
            return false
        }
        do {
            try ManifestEditor.apply(GameDescription(name: name, authors: session.authors.trimmingCharacters(in: .whitespaces),
                                                     releaseDate: date), to: file)
        } catch {
            session.problem = String(describing: error)
            editing = session
            return false
        }
        library.update(game.id) { $0.title = name }
        saveLibrary()
        editing = nil
        refresh()
        return true
    }

    // MARK: removing

    /// Asks before taking games out of the library (the sheet over the window).
    func askToRemove(_ ids: Set<UUID>) {
        guard !ids.isEmpty, !ids.contains(where: { $0 == runningID }) else { return }
        removalScope = library.removalScope(ids)
        removalTrashesFolders = false
        removalTrashesData = false
        removalPending = ids
    }

    func cancelRemoval() {
        removalPending = []
        removalScope = nil
    }

    func removePending() {
        let count = removalPending.count
        let scope = removalScope
        let problems = library.remove(removalPending, trashFolders: removalTrashesFolders, trashData: removalTrashesData)
        let folders = removalTrashesFolders ? (scope?.folders.count ?? 0) : 0
        let data = removalTrashesData ? (scope?.dataFolders.count ?? 0) : 0
        cancelRemoval()
        saveLibrary()
        refresh()
        var parts = ["Removed \(count) \(count == 1 ? "game" : "games") from the library."]
        if folders > 0 { parts.append("\(folders == 1 ? "Its folder is" : "\(folders) folders are") in the Trash.") }
        if data > 0 { parts.append("The savegames are in the Trash.") }
        if folders == 0 && data == 0 { parts.append("The folders and savegames were not touched.") }
        notice = parts.joined(separator: " ")
        if !problems.isEmpty {
            message = "Not everything could be moved to the Trash:\n" + problems.joined(separator: "\n")
        }
    }

    func setCompleted(_ ids: Set<UUID>, _ completed: Bool) {
        for id in ids {
            let finish = games.first { $0.id == id }?.progress.lastTitleFinish?.wholeSeconds
            library.update(id) {
                $0.completed = completed
                // A mark the player takes off stays off: what the journal holds by now does not set it again.
                if !completed, let finish { $0.completionSeen = max(finish, $0.completionSeen ?? finish) }
            }
        }
        saveLibrary()
        refresh()
    }

    // MARK: playing

    var isRunning: Bool { run != nil }

    func canPlay(_ game: LibraryGame) -> Bool {
        engine != nil && game.canPlay && !isRunning
    }

    /// Starts the game: at its title, or - with `fromSlot` - straight from that savegame.
    func play(_ game: LibraryGame, fromSlot slot: Int? = nil) {
        guard canPlay(game), let folder = game.folder else { return }
        // The engine would stop with the same sentence in a box of its own; said here, it comes
        // with the place to mend it.
        if let problem = root.gameDataProblem {
            message = problem + "\n\nThe folder is set in Settings > Folders."
            return
        }
        // The savegames as they are now are put aside first: whatever this session saves over can
        // be had back (Backups, in the savegames' menu).
        let backupProblem = backUpBeforeStart(game)
        if start(folder, id: game.id, name: game.title, arguments: slot.map { ["LOAD=\($0)"] } ?? []) {
            library.update(game.id) { $0.lastPlayed = Date().wholeSeconds }
            saveLibrary()
            refresh()
            if let backupProblem { notice = "\(game.title) is running. \(backupProblem)" }
        }
    }

    @discardableResult
    private func start(_ folder: GameFolder, id: UUID?, name: String? = nil, arguments: [String] = []) -> Bool {
        guard let engine, run == nil else { return false }
        do {
            let link = id.flatMap(makeAskLink)
            run = try EngineLauncher.start(install: engine, game: folder, arguments: arguments + (link == nil ? [] : ["ASK=stdin"]),
                                           input: link?.engineEnd) { [weak self] ended, status in
                MainActor.assumeIsolated { self?.gameEnded(ended, status: status) }
            }
            try? link?.engineEnd.close()   // the engine has its own copy of it now
            askLink = link
            runningID = id
            stopRequested = false
            runningName = name ?? folder.displayName
            notice = "\(runningName) is running."
            return true
        } catch {
            notice = String(describing: error)
            return false
        }
    }

    /// Ends the running game at once, as closing its window would.
    func stop() {
        stopRequested = run != nil
        run?.stop()
    }

    private func gameEnded(_ ended: EngineRun, status: Int32) {
        let name = runningName
        run = nil
        runningID = nil
        endAskLink()
        refresh()   // new saves
        if options.exitWithGame {
            exit(status)
        }
        if status == 0 || stopRequested {
            notice = stopRequested ? "\(name) was stopped." : "\(name) ended."
        } else {
            let how = status > 128 ? "stopped unexpectedly (signal \(status - 128))" : "ended with status \(status)"
            notice = "\(name) \(how)."
            failure = RunFailure(title: "\(name) \(how)",
                                 text: "The log of this run may tell why. It is kept until this game has been started two more times.",
                                 log: ended.log)
        }
    }

    // MARK: Finder

    func showInFinder(_ game: LibraryGame) {
        guard let folder = game.folder else { return }
        NSWorkspace.shared.activateFileViewerSelecting([folder.root])
    }

    func savesFolder(_ game: LibraryGame) -> URL? {
        guard let directory = game.manifest?.userDirectory else { return nil }
        let folder = root.savesFolder(userDirectory: directory)
        return GameFolder.isFolder(folder) ? folder : nil
    }

    func showSaves(_ game: LibraryGame) {
        if let folder = savesFolder(game) {
            NSWorkspace.shared.open(folder)
        }
    }

    /// The log of the game's last run through the manager, if there is one.
    func log(_ game: LibraryGame) -> URL? {
        guard let folder = game.folder else { return nil }
        let log = EngineLauncher.log(for: folder)
        return FileManager.default.fileExists(atPath: log.path) ? log : nil
    }

    func show(log: URL) {
        NSWorkspace.shared.activateFileViewerSelecting([log])
    }

    // MARK: the command line

    func find(_ text: String) -> LibraryGame? {
        games.first { $0.title.localizedStandardContains(text) || $0.entry.path.localizedStandardContains(text) }
    }

    /// --import, --make-manifest, --set-info, --remove: done at once, without a sheet, each result on a line.
    private func runImportOptions() {
        func describe(_ candidate: inout ImportCandidate) {
            guard candidate.makesManifest else { return }
            if let name = options.importName { candidate.description.name = name }
            if let authors = options.importAuthors { candidate.description.authors = authors }
            if let date = options.importDate { candidate.description.releaseDate = GameDescription.normalDate(date) ?? "" }
        }
        func report(_ outcomes: [ImportOutcome]) {
            for outcome in outcomes {
                print("MANAGER_IMPORT: \(outcome.entry == nil ? "not added" : "added") | \(outcome.title) | \(outcome.notes.joined(separator: " / "))")
            }
        }
        for path in options.imports {
            var inspection = importer.inspect(URL(fileURLWithPath: path))
            for refusal in inspection.refusals { print("MANAGER_IMPORT: refused | \(refusal)") }
            for index in inspection.candidates.indices {
                describe(&inspection.candidates[index])
                let candidate = inspection.candidates[index]
                print("MANAGER_CANDIDATE: \(candidate.description.name) | \(candidate.description.authors) | \(candidate.description.releaseDate) | \(candidate.userDirectory) | \(candidate.manifestText) | saves \(candidate.existingSaves)\(candidate.inLibrary ? " | in library" : "")\(candidate.sharesSavesWith.map { " | shares saves with \($0)" } ?? "")")
            }
            report(importer.perform(inspection, mode: options.importMode ?? .link))
            refresh()
        }
        if let text = options.makeManifest, let game = find(text), let folder = game.folder {
            var candidate = importer.candidate(forExisting: folder)
            describe(&candidate)
            var made = folder
            var notes = importer.makeManifest(for: &made, candidate: candidate)
            if made.hasManifest { notes += importer.check(made) }
            report([ImportOutcome(title: candidate.description.name, entry: game.id, notes: notes)])
            refresh()
        }
        if let text = options.setInfo, let game = find(text) {
            beginEdit(game)
            if let name = options.infoName { editing?.name = name }
            if let authors = options.infoAuthors { editing?.authors = authors }
            if let date = options.infoDate { editing?.date = date }
            let saved = saveEdit()
            print("MANAGER_EDIT: \(saved ? "saved" : "not saved") | \(editing?.problem ?? "")")
            editing = nil
        }
        for text in options.remove {
            guard let game = find(text) else { continue }
            askToRemove([game.id])
            removalTrashesFolders = options.removeFiles
            removalTrashesData = options.removeSaves
            if let scope = removalScope {
                print("MANAGER_REMOVAL: \(game.title) | folders \(scope.folders.map(\.path)) | data \(scope.dataFolders.map(\.path)) | saves \(scope.saves) | in place \(scope.inPlace)")
            }
            removePending()
        }
        if let path = options.importShow {
            beginImport([URL(fileURLWithPath: path)])
        }
        if let text = options.removeShow, let game = find(text) { askToRemove([game.id]) }
        if let text = options.editShow, let game = find(text) { beginEdit(game) }
    }

    func applyLaunchOptions() {
        runSettingsOptions()
        if let tab = options.infoTab.flatMap(InfoTab.init) { infoTab = tab }
        if !options.add.isEmpty {
            add(folders: options.add.map { URL(fileURLWithPath: $0) })
        }
        runImportOptions()
        for text in options.markCompleted {
            let ids = Set(games.filter { $0.entry.path.localizedStandardContains(text) }.map(\.id))
            if !ids.isEmpty { setCompleted(ids, true) }
        }
        for text in options.markNotCompleted {
            let ids = Set(games.filter { $0.entry.path.localizedStandardContains(text) }.map(\.id))
            if !ids.isEmpty { setCompleted(ids, false) }
        }
        if let key = options.sort.flatMap(SortKey.init) { sort = key }
        if let text = options.select,
           let game = visibleGames.first(where: {
               $0.title.localizedStandardContains(text) || $0.entry.path.localizedStandardContains(text)
           }) {
            selection = [game.id]
            reveal = game.id
        }
        runInfoOptions()
        runSaveOptions()
        runSupplyOptions()
        runPictureOptions()
        if let seconds = options.sheetCancel {
            DispatchQueue.main.asyncAfter(deadline: .now() + seconds) { [weak self] in
                guard let self else { return }
                self.trleSession = nil
                self.documentShown = nil
                self.editing = nil
                self.saveTrashPending = nil
                self.supplySession = nil
                self.closeBackups()
                self.cancelRemoval()
                self.cancelImport()
            }
        }
        var started = true
        if options.playSelected || options.playSave != nil || options.continueGame {
            if let game = selected, canPlay(game) {
                if options.continueGame {
                    if let save = newestSave(game) { play(game, fromSlot: save.slot) } else { started = false }
                } else {
                    play(game, fromSlot: options.playSave)
                }
            } else {
                started = false
            }
        } else if let path = options.play {
            do {
                started = start(try GameFolder.resolve(URL(fileURLWithPath: path)), id: nil)
            } catch {
                notice = String(describing: error)
                started = false
            }
        }
        if !started && options.exitWithGame {
            FileHandle.standardError.write(Data(((notice ?? "The game could not be started.") + "\n").utf8))
            exit(2)
        }
        if !options.clicks.isEmpty { TestClick.run(options.clicks) }
        if let percent = options.textSize { readingSize = ReadingSize(percent: percent) }
        if let section = options.helpShow {
            helpSection = section
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { self.windowRequest = AppCommands.help }
        }
        if options.aboutShow {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { self.windowRequest = AppCommands.about }
        }
        if let part = options.licenseShow {
            licenseTab = LicenseTab(rawValue: part) ?? .license
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { self.windowRequest = AppCommands.license }
        }
        if let seconds = options.watchdog {
            DispatchQueue.main.asyncAfter(deadline: .now() + seconds) { [weak self] in
                self?.stop()
                DispatchQueue.main.asyncAfter(deadline: .now() + 1) { exit(142) }
            }
        }
    }
}
