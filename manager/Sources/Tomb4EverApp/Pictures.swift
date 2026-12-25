import AppKit
import ImageIO
import SwiftUI
import T4PCore

extension AppModel {
    /// The folder a game's F12 pictures go to (beside its savegames); nil for a game without a manifest.
    func screenshotsFolder(_ game: LibraryGame) -> URL? {
        guard let directory = game.manifest?.userDirectory else { return nil }
        return Screenshots.folder(root: root, userDirectory: directory)
    }

    func pictures(_ game: LibraryGame) -> [Screenshot] {
        guard let folder = screenshotsFolder(game) else { return [] }
        return Screenshots.list(in: folder, game: game.title)
    }

    /// Every game's pictures, the newest first.
    func allPictures() -> [Screenshot] {
        games.flatMap { pictures($0) }.sorted { $0.taken > $1.taken }
    }

    func showPictures(_ game: LibraryGame) {
        guard let folder = screenshotsFolder(game) else { return }
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        NSWorkspace.shared.open(folder)
    }

    func trashPictures(_ pictures: [Screenshot]) {
        var moved = 0
        for picture in pictures where (try? Trash.move(picture.url)) != nil { moved += 1 }
        picturesChanged += 1
        notice = moved == 1 ? "1 picture was moved to the Trash." : "\(moved) pictures were moved to the Trash."
        print("MANAGER_PICTURES: trash | \(moved) of \(pictures.count)")
    }

    /// Starts the slideshow: of one game's pictures, or of all (`game` nil). `first`: the picture to begin with.
    func startSlideshow(game: LibraryGame?, first: Screenshot? = nil, byIdling: Bool = false) {
        let pictures = game.map { self.pictures($0) } ?? allPictures()
        guard !pictures.isEmpty else {
            if !byIdling { notice = "There are no pictures yet. Press F12 in a game to take one." }
            return
        }
        var generator = SystemRandomNumberGenerator()
        // One game's pictures run in the order they were taken, the oldest first; all games' are mixed if so set.
        let base = game == nil ? pictures : Array(pictures.reversed())
        let ordered = Screenshots.order(base, shuffled: game == nil && slideshowShuffle, first: first, using: &generator)
        let tracks = musicFolder.map { SlideshowMusic.tracks(in: $0) } ?? []
        SlideshowController.shared.start(pictures: ordered, seconds: slideshowSeconds, tracks: slideshowMusic ? tracks : [],
                                         endsOnAnyInput: byIdling)
        print("MANAGER_SLIDESHOW: started | pictures \(ordered.count) | seconds \(slideshowSeconds) | mixed \(game == nil && slideshowShuffle) | tracks \(slideshowMusic ? tracks.count : 0) | by idling \(byIdling) | first \(ordered[0].url.lastPathComponent)")
    }

    func chooseMusicFolder() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.prompt = "Choose"
        panel.message = "The folder with the music a slideshow plays"
        if panel.runModal() == .OK, let url = panel.url { musicFolder = url }
    }

    /// Looks every half minute whether the player has been away long enough for the slideshow to start by itself.
    func watchIdling() {
        Timer.scheduledTimer(withTimeInterval: 30, repeats: true) { _ in
            MainActor.assumeIsolated { AppModel.shared.startSlideshowIfIdle() }
        }
    }

    func startSlideshowIfIdle(idleSeconds: Double? = nil) {
        guard slideshowIdleMinutes > 0, NSApp.isActive, !isRunning, !SlideshowController.shared.isShowing,
              NSApp.modalWindow == nil, NSApp.windows.allSatisfy({ $0.attachedSheet == nil }) else { return }
        let idle = idleSeconds ?? CGEventSource.secondsSinceLastEventType(.combinedSessionState, eventType: CGEventType(rawValue: ~0)!)
        if idle >= Double(slideshowIdleMinutes) * 60 { startSlideshow(game: nil, byIdling: true) }
    }

    func runPictureOptions() {
        if let text = options.slideshow {
            DispatchQueue.main.asyncAfter(deadline: .now() + 1) {
                self.startSlideshow(game: text == "game" ? self.selected : nil, byIdling: text == "idle")
            }
        }
        if let seconds = options.slideshowEnd {
            DispatchQueue.main.asyncAfter(deadline: .now() + seconds) { SlideshowController.shared.end() }
        }
        if let name = options.pictureTrash, let game = selected {
            trashPictures(pictures(game).filter { $0.url.lastPathComponent == name })
        }
    }
}

/// Small versions of pictures, made off the main thread and kept while the app runs.
@MainActor
final class Thumbnails: ObservableObject {
    static let shared = Thumbnails()
    private var images: [String: NSImage] = [:]
    private var asked: Set<String> = []
    @Published private(set) var made = 0

    static func downsampled(_ url: URL, pixels: Int) -> CGImage? {
        guard let source = CGImageSourceCreateWithURL(url as CFURL, [kCGImageSourceShouldCache: false] as CFDictionary) else { return nil }
        let options: [CFString: Any] = [kCGImageSourceCreateThumbnailFromImageAlways: true, kCGImageSourceCreateThumbnailWithTransform: true,
                                        kCGImageSourceShouldCacheImmediately: true, kCGImageSourceThumbnailMaxPixelSize: pixels]
        return CGImageSourceCreateThumbnailAtIndex(source, 0, options as CFDictionary)
    }

    func image(for url: URL) -> NSImage? {
        let key = url.path
        if let image = images[key] { return image }
        guard !asked.contains(key) else { return nil }
        asked.insert(key)
        DispatchQueue.global(qos: .userInitiated).async {
            let made = Self.downsampled(url, pixels: 520)
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    if let made { self.images[key] = NSImage(cgImage: made, size: .zero) }
                    self.made += 1
                }
            }
        }
        return nil
    }
}

/// The info pane's "Pictures": what the player took in this game with F12.
struct PicturesSection: View {
    @EnvironmentObject private var model: AppModel
    @ObservedObject private var thumbnails = Thumbnails.shared
    let game: LibraryGame
    @State private var chosen: Set<String> = []

    private static let day: DateFormatter = {
        let format = DateFormatter()
        format.dateStyle = .medium
        format.timeStyle = .short
        return format
    }()

    var body: some View {
        let pictures = model.pictures(game)
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text(pictures.isEmpty ? "No pictures yet" : pictures.count == 1 ? "1 picture" : "\(pictures.count) pictures")
                    .fontWeight(.medium)
                Spacer()
                Button {
                    model.startSlideshow(game: game, first: pictures.first { chosen.contains($0.id) })
                } label: {
                    Label("Slideshow", systemImage: "play.rectangle")
                }
                .disabled(pictures.isEmpty)
                .help("Shows this game's pictures one after another, on the whole screen")
                Button { model.showPictures(game) } label: { Image(systemName: "folder") }
                    .help("Show the pictures' folder in the Finder")
            }
            if pictures.isEmpty {
                Text("Press F12 while you play, and the picture on screen is kept here.")
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            } else {
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 150, maximum: 260), spacing: 10)], spacing: 12) {
                    ForEach(pictures) { picture in
                        VStack(alignment: .leading, spacing: 3) {
                            // A frame of one shape for every picture; the picture fills it and is cut at its edges.
                            Color.primary.opacity(0.06)
                                .aspectRatio(16.0 / 9.0, contentMode: .fit)
                                .overlay {
                                    if let image = thumbnails.image(for: picture.url) {
                                        Image(nsImage: image).resizable().scaledToFill()
                                    }
                                }
                                .clipShape(RoundedRectangle(cornerRadius: 5, style: .continuous))
                            .overlay(RoundedRectangle(cornerRadius: 5, style: .continuous)
                                .strokeBorder(chosen.contains(picture.id) ? Color.accentColor : Color.primary.opacity(0.1),
                                              lineWidth: chosen.contains(picture.id) ? 2.5 : 1))
                            Text(picture.level.isEmpty ? picture.url.lastPathComponent : picture.level)
                                .font(.callout)
                                .lineLimit(1)
                            Text(Self.day.string(from: picture.taken))
                                .font(.caption)
                                .foregroundStyle(.secondary)
                        }
                        .contentShape(Rectangle())
                        .onTapGesture(count: 2) { model.startSlideshow(game: game, first: picture) }
                        .onTapGesture { chosen = chosen == [picture.id] ? [] : [picture.id] }
                        .contextMenu {
                            Button("Slideshow from Here") { model.startSlideshow(game: game, first: picture) }
                            Button("Open") { NSWorkspace.shared.open(picture.url) }
                            Button("Show in Finder") { NSWorkspace.shared.activateFileViewerSelecting([picture.url]) }
                            Button("Copy") {
                                NSPasteboard.general.clearContents()
                                NSPasteboard.general.writeObjects([picture.url as NSURL])
                            }
                            Divider()
                            Button("Move to Trash") { model.trashPictures([picture]) }
                        }
                    }
                }
            }
        }
        .id(model.picturesChanged)
    }
}

/// The settings of the slideshow.
struct SlideshowSettings: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        Form {
            Section {
                Picker("Each picture stays:", selection: $model.slideshowSeconds) {
                    ForEach([3.0, 5.0, 6.0, 8.0, 10.0, 15.0, 20.0, 30.0], id: \.self) { Text("\(Int($0)) seconds").tag($0) }
                }
                Toggle("Mix the pictures of all games", isOn: $model.slideshowShuffle)
                Explanation("A slideshow of all games' pictures shows them in a new order each time. One game's pictures always run in the order they were taken. It goes on until a click or Esc ends it; the arrow keys step, the space bar holds a picture.")
            }
            Section {
                Toggle("Play music", isOn: $model.slideshowMusic)
                LabeledContent("Music folder:") {
                    HStack {
                        Text(model.musicFolder?.path ?? "None chosen")
                            .foregroundStyle(model.musicFolder == nil ? .secondary : .primary)
                            .lineLimit(1)
                            .truncationMode(.middle)
                        Button("Choose…") { model.chooseMusicFolder() }
                        if model.musicFolder != nil { Button("None") { model.musicFolder = nil } }
                    }
                }
                Explanation(model.musicNote)
            }
            Section {
                Picker("Start by itself:", selection: $model.slideshowIdleMinutes) {
                    Text("Never").tag(0)
                    ForEach([2, 5, 10, 15, 30], id: \.self) { Text("after \($0) minutes").tag($0) }
                }
                Explanation("When the app is in front and nothing was touched for that long, the slideshow of all pictures starts; any key or a move of the mouse ends it. Not while a game runs.")
            }
        }
        .formStyle(.grouped)
    }
}
