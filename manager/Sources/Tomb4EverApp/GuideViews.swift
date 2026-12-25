import AppKit
import SwiftUI
import T4PCore

/// The blocks of a guide section, set as a page: text in the system font, tables and commands in a
/// fixed-width font on a quiet panel, headings as small capitals over a hairline.
struct GuideBlocks: View {
    let blocks: [Guide.Block]
    /// Words to mark in the text (the Help window's search).
    var query = ""
    /// The reading size, 1 for the usual one.
    var scale = 1.0
    /// Set when the page keeps its place as the size changes.
    var place: PagePlace?

    private func size(_ points: Double) -> CGFloat { CGFloat((points * scale * 2).rounded() / 2) }

    private func marked(_ text: String) -> AttributedString {
        var result = AttributedString(text)
        // "section 4" leads to section 4.
        if let pattern = try? NSRegularExpression(pattern: "[Ss]ections? (\\d+)") {
            for match in pattern.matches(in: text, range: NSRange(text.startIndex..., in: text)) {
                guard let whole = Range(match.range, in: text), let number = Range(match.range(at: 1), in: text),
                      let range = Range(whole, in: result) else { continue }
                result[range].link = URL(string: "t4p-help://section/\(text[number])")
            }
        }
        // A web address opens in the browser.
        if let pattern = try? NSRegularExpression(pattern: "https://[A-Za-z0-9./_?=&%#~-]*[A-Za-z0-9/]") {
            for match in pattern.matches(in: text, range: NSRange(text.startIndex..., in: text)) {
                guard let whole = Range(match.range, in: text), let range = Range(whole, in: result) else { continue }
                result[range].link = URL(string: String(text[whole]))
            }
        }
        let wanted = query.trimmingCharacters(in: .whitespaces)
        if wanted.count >= 2 {
            var from = text.startIndex
            while let found = text.range(of: wanted, options: [.caseInsensitive, .diacriticInsensitive], range: from..<text.endIndex) {
                if let range = Range(found, in: result) {
                    result[range].backgroundColor = Color.yellow.opacity(0.45)
                    result[range].foregroundColor = Color.black
                }
                from = found.upperBound
            }
        }
        return result
    }

    var body: some View {
        VStack(alignment: .leading, spacing: size(11)) {
            ForEach(Array(blocks.enumerated()), id: \.offset) { at, block in
                Group {
                switch block {
                case .heading(let text):
                    VStack(alignment: .leading, spacing: 5) {
                        Text(marked(text))
                            .font(.system(size: size(12), weight: .semibold))
                            .tracking(0.9)
                            .foregroundStyle(.secondary)
                        Rectangle().fill(.quaternary).frame(height: 1)
                    }
                    .padding(.top, 14)
                case .paragraph(let text):
                    Text(marked(text))
                        .font(.system(size: size(14)))
                        .lineSpacing(size(4))
                        .fixedSize(horizontal: false, vertical: true)
                case .term(let text):
                    Text(marked(text))
                        .font(.system(size: size(14), weight: .semibold))
                        .fixedSize(horizontal: false, vertical: true)
                        .padding(.top, 4)
                case .indented(let text):
                    Text(marked(text))
                        .font(.system(size: size(14)))
                        .lineSpacing(size(4))
                        .fixedSize(horizontal: false, vertical: true)
                        .padding(.leading, 18)
                        .padding(.top, -5)
                case .bullets(let items):
                    VStack(alignment: .leading, spacing: 7) {
                        ForEach(Array(items.enumerated()), id: \.offset) { _, item in
                            HStack(alignment: .firstTextBaseline, spacing: 9) {
                                Circle().fill(.tint).frame(width: size(5), height: size(5)).alignmentGuide(.firstTextBaseline) { $0[.bottom] + size(3.5) }
                                Text(marked(item))
                                    .font(.system(size: size(14)))
                                    .lineSpacing(size(4))
                                    .fixedSize(horizontal: false, vertical: true)
                            }
                        }
                    }
                    .padding(.leading, 4)
                case .fixed(let text):
                    ScrollView(.horizontal, showsIndicators: scale > 1) {   // a table can be wider than the page then
                        Text(marked(text))
                            .font(.system(size: size(12), design: .monospaced))
                            .lineSpacing(3)
                            .fixedSize()
                            .padding(.horizontal, 14)
                            .padding(.vertical, 11)
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.primary.opacity(0.055)))
                    .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.primary.opacity(0.07)))
                }
                }
                .pageBlock(at, place)
            }
        }
        .textSelection(.enabled)
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// Help: the player's guide, a section at a time, with a list of the sections and a search over all of them.
struct HelpView: View {
    @EnvironmentObject private var model: AppModel
    @State private var query = ""
    @State private var places = PagePlaces()
    private let guide = Guide.load(resources: AppResources.folder())

    private var shown: [Guide.Section] {
        let wanted = query.trimmingCharacters(in: .whitespaces)
        guard let guide else { return [] }
        return wanted.count < 2 ? guide.sections : guide.sections.filter { $0.contains(wanted) }
    }

    private var scale: Double { model.readingSize.scale }

    private func matches(_ section: Guide.Section) -> Int {
        let wanted = query.trimmingCharacters(in: .whitespaces)
        guard wanted.count >= 2 else { return 0 }
        return section.blocks.reduce(0) { $0 + $1.text.lowercased().components(separatedBy: wanted.lowercased()).count - 1 }
    }

    var body: some View {
        NavigationSplitView {
            List(shown, selection: $model.helpSection) { section in
                HStack(spacing: 9) {
                    Text(section.number == 0 ? "·" : String(section.number))
                        .font(.system(size: 11, weight: .semibold, design: .rounded))
                        .foregroundStyle(.secondary)
                        .frame(width: 20, height: 20)
                        .background(Circle().fill(Color.primary.opacity(0.07)))
                    Text(section.title)
                        .font(.system(size: 13 * min(scale, 1.5)))
                        .lineLimit(3)
                    Spacer(minLength: 2)
                    if matches(section) > 0 {
                        Text(String(matches(section))).font(.caption).monospacedDigit().foregroundStyle(.secondary)
                    }
                }
                .padding(.vertical, 2)
                .tag(section.number)
            }
            .searchable(text: $query, placement: .sidebar, prompt: "Search the guide")
            .overlay {
                if guide != nil, shown.isEmpty { ContentUnavailableView.search(text: query) }
            }
            .frame(minWidth: 250)
            .navigationSplitViewColumnWidth(min: 250, ideal: 290, max: 380)
        } detail: {
            if let section = guide?.sections.first(where: { $0.number == model.helpSection }) {
                ScrollViewReader { reader in
                ScrollView {
                    VStack(alignment: .leading, spacing: 0) {
                        Text(section.number == 0 ? "TOMB4EVER" : "SECTION \(section.number)")
                            .font(.system(size: 11 * scale, weight: .semibold))
                            .tracking(1.4)
                            .foregroundStyle(.tint)
                        Text(section.title)
                            .font(.system(size: 28 * min(scale, 1.5), weight: .bold))
                            .fixedSize(horizontal: false, vertical: true)
                            .padding(.top, 3)
                            .padding(.bottom, 16)
                        GuideBlocks(blocks: section.blocks, query: query, scale: scale, place: places.page(section.number))
                    }
                    .frame(maxWidth: 700 * scale, alignment: .leading)
                    .padding(.horizontal, 40)
                    .padding(.vertical, 30)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .pageContent(places.page(section.number))
                }
                .keepsPlace(places.page(section.number), reader, size: model.readingSize)
                }
                .id(section.number)   // a new section starts at its top
                .background(Color(nsColor: .textBackgroundColor))
            } else if guide == nil {
                ContentUnavailableView("The guide is missing from this copy of the app.", systemImage: "book.closed")
            } else {
                ContentUnavailableView("Choose a section", systemImage: "book")
            }
        }
        .environment(\.openURL, OpenURLAction { url in
            if url.scheme == "t4p-help", let number = Int(url.lastPathComponent),
               guide?.sections.contains(where: { $0.number == number }) == true {
                model.helpSection = number
                return .handled
            }
            model.openInBrowser(url)
            return .handled
        })
        .toolbar { ToolbarItem(placement: .primaryAction) { ReadingSizeButtons() } }
        .frame(minWidth: 760, minHeight: 480)
        .onAppear { if let wanted = model.options.helpQuery { query = wanted } }
    }
}

/// License: the licence the app is released under, the people whose work it builds on, and every notice.
struct LicenseView: View {
    @EnvironmentObject private var model: AppModel
    @State private var place = PagePlace()
    private let folder = AppResources.folder().appendingPathComponent("licences")

    private func text(_ name: String) -> String {
        (try? String(contentsOf: folder.appendingPathComponent(name), encoding: .utf8))
            ?? "This file is missing from this copy of the app: \(name)"
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            VStack(alignment: .leading, spacing: 4) {
                Text("Tomb4Ever for macOS").font(.title2.weight(.semibold))
                Text("Copyright (C) 2026 Tarzno and Anthropic Claude. Based on Tomb4Plus by SaracenOne and TOMB4 by Troye.")
                    .foregroundStyle(.secondary)
                Text("This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License, version 3. It comes without any warranty. The start-up pictures and the icon are fan art: not for sale, and not covered by the GPL.")
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            .padding(.horizontal, 20)
            .padding(.top, 18)
            HStack {
                Picker("", selection: $model.licenseTab) {
                    Text("License").tag(LicenseTab.license)
                    Text("Acknowledgements").tag(LicenseTab.acknowledgements)
                    Text("All Notices").tag(LicenseTab.notices)
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                .fixedSize()
                Spacer(minLength: 12)
                ReadingSizeButtons()
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 12)
            Divider()
            switch model.licenseTab {
            case .license:
                TextViewer(text: text("LICENSE"), rich: nil, scale: model.readingSize.scale).id("license")
            case .acknowledgements:
                ScrollViewReader { reader in
                ScrollView {
                    GuideBlocks(blocks: Guide(text: text("ACKNOWLEDGEMENTS.txt")).sections.first?.blocks ?? [], scale: model.readingSize.scale, place: place)
                        .frame(maxWidth: 700 * model.readingSize.scale, alignment: .leading)
                        .padding(.horizontal, 28)
                        .padding(.vertical, 20)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .pageContent(place)
                }
                .keepsPlace(place, reader, size: model.readingSize)
                }
                .background(Color(nsColor: .textBackgroundColor))
            case .notices:
                TextViewer(text: text("THIRD_PARTY_NOTICES.md"), rich: nil, scale: model.readingSize.scale).id("notices")
            }
        }
        .frame(minWidth: 620, minHeight: 420)
    }
}

enum LicenseTab: String {
    case license, acknowledgements, notices
}

/// About: what the app is, whose work it stands on, and where to read more.
struct AboutView: View {
    @Environment(\.openWindow) private var openWindow
    @EnvironmentObject private var model: AppModel

    private var version: String {
        Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "development build"
    }

    private func credit(_ name: String, _ what: String) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
            Text(name).fontWeight(.semibold).frame(width: 118, alignment: .trailing)
            Text(what).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 0)
        }
        .font(.system(size: 12))
    }

    var body: some View {
        VStack(spacing: 0) {
            Image(nsImage: NSApp.applicationIconImage)
                .resizable()
                .frame(width: 112, height: 112)
                .padding(.top, 22)
            Text("Tomb4Ever")
                .font(.system(size: 26, weight: .bold))
                .padding(.top, 4)
            Text("Version \(version)")
                .font(.system(size: 12))
                .foregroundStyle(.secondary)
            Text("Custom Tomb Raider levels, native on Apple Silicon.")
                .font(.system(size: 13))
                .padding(.top, 10)
            Text("An unofficial fan project, free of charge.")
                .font(.system(size: 12))
                .foregroundStyle(.secondary)
                .padding(.top, 1)

            Text("Special thanks to")
                .font(.system(size: 13, weight: .semibold))
                .padding(.top, 18)
            VStack(alignment: .leading, spacing: 5) {
                credit("SaracenOne", "Tomb4Plus, the project this app is a fork of")
                credit("Troye", "TOMB4, the open reimplementation of the engine")
                credit("Paolone", "TRNG, the engine most custom levels are built for")
                credit("Many others", "FLEP, TREP, the plugins and the libraries - all named under License")
                credit("The level builders", "whose games this is for")
            }
            .padding(.horizontal, 26)
            .padding(.top, 7)

            HStack(spacing: 10) {
                Button("License") { openWindow(id: AppCommands.license) }
                Button("Help") { openWindow(id: AppCommands.help) }
                Button("trle.net") { model.openInBrowser(URL(string: "https://www.trle.net/")!) }
                    .help("Where the custom levels are")
            }
            .padding(.top, 18)

            Text("Copyright © 2026 Tarzno and Anthropic Claude. GPL-3.0.\n\(Notice.ownership)\nThe start-up pictures and the icon are fan art: not for sale, not under the GPL.")
                .font(.system(size: 10.5))
                .foregroundStyle(.tertiary)
                .multilineTextAlignment(.center)
                .fixedSize(horizontal: false, vertical: true)
                .padding(.horizontal, 24)
                .padding(.top, 16)
                .padding(.bottom, 18)
        }
        .frame(width: 470)
    }
}
