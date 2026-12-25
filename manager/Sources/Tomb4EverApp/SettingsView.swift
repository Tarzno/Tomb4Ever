import AppKit
import SwiftUI
import T4PCore

enum SettingsTab: String, CaseIterable, Identifiable {
    case general, display, videos, slideshow, claude, folders

    var id: String { rawValue }

    /// Each tab as high as what it holds, so that none scrolls (a grouped form takes whatever
    /// height it is given and scrolls the rest).
    var height: CGFloat {
        switch self {
        case .general: return 215
        case .display: return 500
        case .videos: return 205
        case .slideshow: return 415
        case .claude: return 375
        case .folders: return 430
        }
    }
}

/// The settings window (the cog in the library window, or Command-comma). What the engine reads
/// is written to `config.ini` at once and holds for every game from its next start - also when a
/// game is started from the command line; the rest is the app's own.
struct SettingsView: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        TabView(selection: $model.settingsTab) {
            GeneralSettings()
                .tabItem { Label("General", systemImage: "gearshape") }
                .tag(SettingsTab.general)
            DisplaySettings()
                .tabItem { Label("Display", systemImage: "display") }
                .tag(SettingsTab.display)
            VideoSettings()
                .tabItem { Label("Videos", systemImage: "film") }
                .tag(SettingsTab.videos)
            SlideshowSettings()
                .tabItem { Label("Slideshow", systemImage: "play.rectangle") }
                .tag(SettingsTab.slideshow)
            ClaudeSettings()
                .tabItem { Label("Claude", systemImage: "text.bubble") }
                .tag(SettingsTab.claude)
            FolderSettings()
                .tabItem { Label("Folders", systemImage: "folder") }
                .tag(SettingsTab.folders)
        }
        .frame(width: 600, height: model.settingsTab.height + extraHeight)
        .onAppear {
            model.reloadSettings()
            model.loadFFmpeg()
        }
        .alert("Tomb4Ever", isPresented: messageShown) {
            Button("OK") { model.settingsMessage = nil }
        } message: {
            Text(model.settingsMessage ?? "")
        }
        .sheet(item: $model.savesFolderRequest) { plan in SavesMoveSheet(plan: plan) }
    }

    private var messageShown: Binding<Bool> {
        Binding(get: { model.settingsMessage != nil }, set: { if !$0 { model.settingsMessage = nil } })
    }

    /// Room for the rows that are there only sometimes.
    private var extraHeight: CGFloat {
        if model.settingsTab == .claude { return model.claude == nil ? 38 : 0 }
        guard model.settingsTab == .folders else { return 0 }
        return (model.savesFolderProblem != nil ? 70 : 0) + (model.savesFolderBusy ? 36 : 0)
    }
}

/// A line of small grey text under a setting.
struct Explanation: View {
    let text: String

    init(_ text: String) { self.text = text }

    var body: some View {
        Text(text)
            .font(.callout)
            .foregroundStyle(.secondary)
            .fixedSize(horizontal: false, vertical: true)
    }
}

private struct GeneralSettings: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        Form {
            Section {
                Toggle("Show the start-up picture", isOn: $model.showSplash)
                Explanation("A picture when the app starts; a click or a key opens the library.")
            }
            Section {
                Picker("A game's folder that is added:", selection: $model.importMode) {
                    ForEach(ImportMode.allCases, id: \.self) { Text($0.label).tag($0) }
                }
                Explanation("What the sheet that adds a game proposes; it can be changed there each time. An archive (.zip, .7z, .rar) is always unpacked into the games folder.")
            }
        }
        .formStyle(.grouped)
    }
}

private struct DisplaySettings: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        Form {
            Section {
                Picker("Window size:", selection: resolution) {
                    ForEach(model.resolutions, id: \.self) { Text($0.label).tag($0) }
                }
                Picker("Display:", selection: binding(\.windowed)) {
                    Text("In a window").tag(true)
                    Text("Full screen (the display's own resolution)").tag(false)
                }
            }
            Section("Graphics") {
                Toggle("Bilinear texture filtering", isOn: binding(\.filter))
                Toggle("Bump mapping", isOn: binding(\.bumpMapping))
                Toggle("Volumetric FX", isOn: binding(\.volumetric))
                Explanation("Some games decide Volumetric FX themselves, as their original programs do: The Quest of Gold (always off), Tomb Raider Redux and Himalayan Mysteries (per level), and games whose settings file asks for distance fog (Plain of Jars).")
            }
            Section("Text") {
                Picker("Narration and notes:", selection: binding(\.narrationFont)) {
                    Text("Automatic (the game's own font where it ships one)").tag(1)
                    Text("The game's own font").tag(2)
                    Text("Smooth TrueType").tag(3)
                }
            }
            Section {
                Explanation("These settings hold for every game, from its next start. Keys, sound volume and the other options are set in each game's own Options menu.")
            }
        }
        .formStyle(.grouped)
    }

    private func binding<Value>(_ path: WritableKeyPath<EngineSettings, Value>) -> Binding<Value> {
        Binding(get: { model.engineSettings[keyPath: path] },
                set: { value in model.changeEngine { $0[keyPath: path] = value } })
    }

    private var resolution: Binding<Resolution> {
        Binding(get: { Resolution(width: model.engineSettings.width, height: model.engineSettings.height) },
                set: { chosen in
                    model.changeEngine {
                        $0.width = chosen.width
                        $0.height = chosen.height
                    }
                })
    }
}

private struct VideoSettings: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        Form {
            Section {
                LabeledContent("FFmpeg:") {
                    Text(model.ffmpegText)
                        .lineLimit(2)
                        .truncationMode(.middle)
                        .multilineTextAlignment(.trailing)
                        .textSelection(.enabled)
                }
                HStack {
                    Spacer()
                    Button("Find Automatically") { model.useAutomaticFFmpeg() }
                        .disabled(model.engineSettings.ffmpegPath == nil)
                    Button("Choose…") { model.chooseFFmpeg() }
                }
                Explanation(model.ffmpegNote)
            }
        }
        .formStyle(.grouped)
    }
}

private struct FolderSettings: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        Form {
            Section("Games") {
                FolderRow(folder: model.gamesFolder, isDefault: model.gamesFolderIsDefault,
                          choose: { model.chooseGamesFolder() }, reset: { model.resetGamesFolder() })
                Explanation("Where games go that Tomb4Ever copies, moves or unpacks. Games that are in the library keep their place.")
            }
            Section("Savegames") {
                FolderRow(folder: model.savesFolder, isDefault: model.savesFolderIsDefault,
                          choose: { model.chooseSavesFolder() }, reset: { model.resetSavesFolder() })
                    .disabled(model.isRunning || model.savesFolderBusy)
                if model.savesFolderProblem != nil {
                    // The folder's name stands above; the long sentence is the one a start gives.
                    Label("This folder cannot be used: it does not exist (a disk that is not connected?) or is not a full path. No game will start until it is there again, or another folder is chosen.",
                          systemImage: "exclamationmark.triangle.fill")
                        .foregroundStyle(.orange)
                        .font(.callout)
                        .fixedSize(horizontal: false, vertical: true)
                }
                if model.savesFolderBusy {
                    HStack(spacing: 8) {
                        ProgressView().controlSize(.small)
                        Text("Moving the savegames…")
                    }
                }
                Explanation(model.isRunning
                    ? "The savegame folder cannot be changed while a game is running."
                    : "Each game keeps its savegames in a folder of its own inside this one. When you choose another folder, the app offers to move them there.")
            }
        }
        .formStyle(.grouped)
    }
}

private struct FolderRow: View {
    let folder: URL
    let isDefault: Bool
    let choose: () -> Void
    let reset: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(folder.path)
                .lineLimit(2)
                .truncationMode(.middle)
                .textSelection(.enabled)
                .help(folder.path)
            HStack {
                Button("Choose…", action: choose)
                Button("Show in Finder") { AppModel.showFolder(folder) }
                Spacer()
                Button("Use the Usual Folder", action: reset)
                    .disabled(isDefault)
            }
        }
    }
}

/// Asked when another savegame folder is chosen and the present one holds savegames.
struct SavesMoveSheet: View {
    @EnvironmentObject private var model: AppModel
    let plan: SaveRelocation.Plan

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(plan.conflicts.isEmpty ? "Move the savegames to the new folder?" : "The new folder already holds savegames")
                .font(.headline)
            Text(model.savesMoveText(plan))
                .fixedSize(horizontal: false, vertical: true)
            Group {
                Text("From: \(plan.from.path)")
                Text("To: \(plan.to.path)")
            }
            .font(.callout)
            .foregroundStyle(.secondary)
            .lineLimit(2)
            .truncationMode(.middle)
            HStack {
                Button("Cancel", role: .cancel) { model.savesFolderRequest = nil }
                    .keyboardShortcut(.cancelAction)
                Spacer()
                Button("Use the New Folder As It Is") { model.answerSavesFolder(move: false) }
                if plan.canMove {
                    Button("Move the Savegames") { model.answerSavesFolder(move: true) }
                        .keyboardShortcut(.defaultAction)
                }
            }
            .padding(.top, 4)
        }
        .padding(20)
        .frame(width: 520)
    }
}

extension SaveRelocation.Plan: Identifiable {
    public var id: String { from.path + "\n" + to.path }
}

/// A window size the engine can be given.
struct Resolution: Hashable {
    var width: Int
    var height: Int

    var label: String { "\(width) x \(height)" }
}
