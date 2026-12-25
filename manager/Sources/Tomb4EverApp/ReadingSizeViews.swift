import AppKit
import SwiftUI
import T4PCore

/// The keys of the menus, and which window View > Larger Text, Smaller Text and Normal Text Size are for.
enum MenuKeys {
    /// The windows whose text follows the reading size, by their scene's name - and a readme, which is a sheet.
    @MainActor static func watchWindows() {
        let scenes = [AppCommands.help, AppCommands.license, AppCommands.walkthrough]
        for name in [NSWindow.didBecomeKeyNotification, NSWindow.didResignKeyNotification] {
            NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { _ in
                DispatchQueue.main.async {
                    MainActor.assumeIsolated {
                        let model = AppModel.shared, front = NSApp.keyWindow?.identifier?.rawValue ?? ""
                        let reading = scenes.contains { front.hasPrefix($0) } || (NSApp.keyWindow?.isSheet == true && model.documentShown != nil)
                        if model.readingInFront != reading { model.readingInFront = reading }
                    }
                }
            }
        }
    }

    /// SwiftUI brings a menu's entries up to date when the menu is OPENED. A key pressed before that met the entry as it stood
    /// at the app's start: Command-P did nothing until the Game menu had been opened once (found in 2026-12). So the menus
    /// are brought up to date at every Command key, as opening them does.
    /// On keyboards whose plus sign needs Shift (the American one), Command and the plus key arrive as "=": taken for
    /// Command-plus, as browsers do.
    @MainActor static func watchKeys() {
        NSEvent.addLocalMonitorForEvents(matching: .keyDown) { event in
            guard event.modifierFlags.contains(.command) else { return event }
            for menu in (NSApp.mainMenu?.items ?? []).compactMap(\.submenu) { menu.delegate?.menuNeedsUpdate?(menu) }
            guard event.modifierFlags.intersection([.command, .option, .control]) == .command, event.charactersIgnoringModifiers == "=" else { return event }
            return NSEvent.keyEvent(with: .keyDown, location: event.locationInWindow, modifierFlags: [.command], timestamp: event.timestamp,
                                    windowNumber: event.windowNumber, context: nil, characters: "+", charactersIgnoringModifiers: "+",
                                    isARepeat: event.isARepeat, keyCode: event.keyCode) ?? event
        }
    }
}

/// "− 115% +" in a reading window; the number goes back to the usual size.
struct ReadingSizeButtons: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        HStack(spacing: 2) {
            Button { model.readingSize = model.readingSize.smaller } label: { Image(systemName: "minus").frame(width: 20, height: 18) }
                .disabled(model.readingSize.isSmallest)
                .help("Smaller text (Command and −)")
                .accessibilityLabel("Smaller text")
            Button { model.readingSize = .normal } label: { Text("\(model.readingSize.percent)%").monospacedDigit().frame(width: 42) }
                .help("Text size. A click sets the normal size (Command-0)")
                .accessibilityLabel("Text size \(model.readingSize.percent) percent, back to normal")
            Button { model.readingSize = model.readingSize.larger } label: { Image(systemName: "plus").frame(width: 20, height: 18) }
                .disabled(model.readingSize.isLargest)
                .help("Larger text (Command and +)")
                .accessibilityLabel("Larger text")
        }
        .buttonStyle(.borderless)
        .focusable(false)   // else the minus takes the keyboard in a readme's sheet
        .fixedSize()
    }
}

/// Which line of a page stands at the top of its window, as a block and a part of its height. Kept by the page as it
/// scrolls; when the text size changes the page goes back there, whatever the blocks above have become.
@MainActor final class PagePlace {
    fileprivate var blocks: [Int: CGRect] = [:]
    fileprivate var window: CGFloat = 0
    fileprivate var top: (block: Int, part: CGFloat)?

    fileprivate func scrolled(to offset: CGFloat) {
        // The last block that begins at or above the window's top edge; the first block's own margin counts as no place.
        top = blocks.filter { $0.value.minY <= offset + 1 }.max { $0.value.minY < $1.value.minY }.map { ($0.key, min(1, max(0, (offset - $0.value.minY) / max(1, $0.value.height)))) }
    }

    /// Where scrollTo has to align the block so that its line is at the window's top again: scrollTo puts the point y of the
    /// block on the point y of the window.
    fileprivate func anchor(_ place: (block: Int, part: CGFloat)) -> UnitPoint {
        guard let height = blocks[place.block]?.height, abs(height - window) > 1 else { return .top }
        return UnitPoint(x: 0, y: place.part * height / (height - window))
    }
}

/// A place for each page of a window that shows one at a time.
@MainActor final class PagePlaces {
    private var pages: [Int: PagePlace] = [:]

    func page(_ number: Int) -> PagePlace {
        if let known = pages[number] { return known }
        let new = PagePlace()
        pages[number] = new
        return new
    }
}

extension View {
    /// A block of a page that keeps its place.
    func pageBlock(_ id: Int, _ place: PagePlace?) -> some View {
        background {
            if let place {
                GeometryReader { box in
                    let frame = box.frame(in: .named("page"))
                    Color.clear
                        .onAppear { place.blocks[id] = frame }
                        .onChange(of: frame) { _, now in place.blocks[id] = now }
                }
            }
        }
        .id(id)
    }

    /// What is inside the page's ScrollView.
    func pageContent(_ place: PagePlace) -> some View {
        coordinateSpace(name: "page").background {
            GeometryReader { box in
                Color.clear
                    .onAppear { place.top = nil }   // a page is opened at its start
                    .onChange(of: box.frame(in: .named("window")).minY) { _, now in place.scrolled(to: -now) }
            }
        }
    }

    /// The page's ScrollView itself, inside a ScrollViewReader.
    func keepsPlace(_ place: PagePlace, _ reader: ScrollViewProxy, size: ReadingSize) -> some View {
        coordinateSpace(name: "window")
            .background {
                GeometryReader { box in
                    Color.clear.onAppear { place.window = box.size.height }.onChange(of: box.size.height) { _, now in place.window = now }
                }
            }
            .onChange(of: size) { _, _ in
                guard let top = place.top else { return }
                DispatchQueue.main.async {
                    reader.scrollTo(top.block, anchor: place.anchor(top))
                    if TestClick.enabled { print("MANAGER_TEXT: back to block \(top.block) at \(Int(top.part * 100))%") }
                }
            }
    }
}
