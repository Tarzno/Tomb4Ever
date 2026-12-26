// The window of the disk image: its picture, its layout, and a check of what Finder stored. manager/make_dmg.sh uses all three.
//
//   swift manager/tools/dmg_window.swift <out.png> [1|2]        draw the picture at that scale
//   swift manager/tools/dmg_window.swift --mock <out.png>       the picture with the icons and their names on it, as light and as dark mode
//                                                               show it, to judge it without building an image
//   swift manager/tools/dmg_window.swift --layout               the layout for the shell
//   swift manager/tools/dmg_window.swift --check <volume> [--fix]   the icon places and the window's options in the volume's .DS_Store;
//                                                               --fix puts back icons Finder moved and switches off its bars
//
// Coordinates are Finder's: points, origin top left, an icon's position is its centre. Finder writes icon names black in light mode and white
// in dark mode, whatever is behind them: they stand on plates of a middle tone. The ownership notice is read from Sources/T4PCore/Notice.swift,
// so it has one wording everywhere. The picture shows no figure on purpose - only the app's own icon does.

import AppKit
import CoreText

let manager = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()

// MARK: Layout (make_dmg.sh reads it with --layout)

let windowWidth: CGFloat = 680, windowHeight: CGFloat = 500     // inside the window, without the title bar
let width: CGFloat = 760, height: CGFloat = 580                 // larger, so a slightly bigger window never runs out of picture
let iconSize: CGFloat = 112, textSize: CGFloat = 13
let appIcon = CGPoint(x: 180, y: 206), applicationsIcon = CGPoint(x: 500, y: 206)
let labelY = appIcon.y + iconSize / 2 + 18                      // the middle of the names (measured in Finder, macOS 27)
let plateWidth: CGFloat = 148, plateHeight: CGFloat = 28
// Finder can show a tab bar, which takes 40 points off the bottom: everything to be read stands above windowHeight - 40.
let hiddenY = Int(height) + 160                                 // the volume's hidden files, for a Finder that shows them
let appName = "Tomb4Ever.app"
let hiddenItems = [".background", ".VolumeIcon.icns", ".fseventsd", ".Trashes"]
let args = CommandLine.arguments

if args.count > 1, args[1] == "--layout" {
    print("WIN_W=\(Int(windowWidth)) WIN_H=\(Int(windowHeight)) ICON=\(Int(iconSize)) TEXT=\(Int(textSize))",
          "APP_X=\(Int(appIcon.x)) APP_Y=\(Int(appIcon.y))",
          "APPS_X=\(Int(applicationsIcon.x)) APPS_Y=\(Int(applicationsIcon.y)) HIDDEN_Y=\(hiddenY)")
    exit(0)
}

// MARK: Check (and fix) Finder's .DS_Store

/// Every icon place in a .DS_Store: name → (x, y) and the byte offset of x.
/// A record is the name (a count of UTF-16 units, then the units), "Iloc",
/// "blob", 16, then x and y as big-endian 32-bit integers.
func places(_ raw: [UInt8]) -> [String: (x: Int, y: Int, at: Int)] {
    func u32(_ i: Int) -> Int {
        Int(raw[i]) << 24 | Int(raw[i + 1]) << 16 | Int(raw[i + 2]) << 8 | Int(raw[i + 3])
    }
    func i32(_ i: Int) -> Int { Int(Int32(bitPattern: UInt32(u32(i)))) }
    let tag = Array("Ilocblob".utf8)
    var out: [String: (Int, Int, Int)] = [:]
    var i = 0
    while i + 20 <= raw.count {
        if Array(raw[i..<i + 8]) == tag && u32(i + 8) == 16 {
            var j = i - 2
            while j >= 4 {
                let n = u32(j - 4)
                if n > 0 && n < 256 && j + 2 * n == i {
                    let units = stride(from: j, to: i, by: 2).map { UInt16(raw[$0]) << 8 | UInt16(raw[$0 + 1]) }
                    out[String(decoding: units, as: UTF16.self)] = (i32(i + 12), i32(i + 16), i + 12)
                    break
                }
                j -= 2
            }
            i += 20
        } else {
            i += 1
        }
    }
    return out.mapValues { (x: $0.0, y: $0.1, at: $0.2) }
}

/// The property list stored under a four-letter code ("bwsp" window, "icvp" icon view).
func plist(_ raw: [UInt8], _ code: String) -> [String: Any]? {
    let tag = Array((code + "blob").utf8)
    guard let i = (0...(raw.count - 12)).first(where: { Array(raw[$0..<$0 + 8]) == tag }) else { return nil }
    let n = Int(raw[i + 8]) << 24 | Int(raw[i + 9]) << 16 | Int(raw[i + 10]) << 8 | Int(raw[i + 11])
    let data = Data(raw[(i + 12)..<(i + 12 + n)])
    return try? PropertyListSerialization.propertyList(from: data, format: nil) as? [String: Any]
}

/// Sets the given true booleans of the binary property list stored under
/// `code` to false, in place (a boolean is one byte: 0x09 true, 0x08 false,
/// so nothing else in the file moves). Returns the keys it switched.
func switchOff(_ raw: inout [UInt8], code: String, keys: Set<String>) -> [String] {
    let tag = Array((code + "blob").utf8)
    guard let i = (0...(raw.count - 12)).first(where: { Array(raw[$0..<$0 + 8]) == tag }) else { return [] }
    let base = i + 12
    func int(_ at: Int, _ size: Int) -> Int { (0..<size).reduce(0) { $0 << 8 | Int(raw[base + at + $1]) } }
    let n = Int(raw[i + 8]) << 24 | Int(raw[i + 9]) << 16 | Int(raw[i + 10]) << 8 | Int(raw[i + 11])
    guard n > 40, Array(raw[base..<base + 8]) == Array("bplist00".utf8) else { return [] }
    // Trailer: offset int size, object ref size, object count, top object, offset table.
    let offsetSize = Int(raw[base + n - 26]), refSize = Int(raw[base + n - 25])
    let top = int(n - 16, 8), table = int(n - 8, 8)
    func offset(_ object: Int) -> Int { int(table + object * offsetSize, offsetSize) }
    /// Count of a container or string at `at`, and the length of its header.
    func count(_ at: Int) -> (Int, Int) {
        let low = Int(raw[base + at] & 0x0F)
        if low != 0x0F { return (low, 1) }
        let size = 1 << Int(raw[base + at + 1] & 0x0F)
        return (int(at + 2, size), 2 + size)
    }
    let dict = offset(top)
    guard raw[base + dict] >> 4 == 0xD else { return [] }
    let (entries, header) = count(dict)
    var switched: [String] = []
    for k in 0..<entries {
        let key = offset(int(dict + header + k * refSize, refSize))
        let value = offset(int(dict + header + (entries + k) * refSize, refSize))
        guard raw[base + key] >> 4 == 0x5 else { continue }          // ASCII string
        let (length, h) = count(key)
        let name = String(decoding: raw[(base + key + h)..<(base + key + h + length)], as: UTF8.self)
        if keys.contains(name) && raw[base + value] == 0x09 {
            raw[base + value] = 0x08
            switched.append(name)
        }
    }
    return switched
}

if args.count > 2, args[1] == "--check" {
    let fix = args.contains("--fix")
    let url = URL(fileURLWithPath: args[2]).appendingPathComponent(".DS_Store")
    guard var raw = try? [UInt8](Data(contentsOf: url)) else {
        print("dmg_window: no .DS_Store in \(args[2])"); exit(1)
    }
    var want: [String: (Int, Int)] = [appName: (Int(appIcon.x), Int(appIcon.y)),
                                      "Applications": (Int(applicationsIcon.x), Int(applicationsIcon.y))]
    for (k, name) in hiddenItems.enumerated() { want[name] = (Int(appIcon.x) + 140 * k, hiddenY) }
    var problems: [String] = []
    var moved: [String] = []
    let got = places(raw)
    for (name, place) in want.sorted(by: { $0.key < $1.key }) {
        guard let p = got[name] else {
            // Hidden files only get a place if Finder could script them.
            if !hiddenItems.contains(name) { problems.append("\(name): no place stored") }
            continue
        }
        if (p.x, p.y) != place {
            if fix {
                for (k, v) in [place.0, place.1].enumerated() {
                    let bits = UInt32(bitPattern: Int32(v))
                    for b in 0..<4 { raw[p.at + 4 * k + b] = UInt8(truncatingIfNeeded: bits >> (24 - 8 * b)) }
                }
                moved.append("\(name) \(p.x),\(p.y) → \(place.0),\(place.1)")
            } else {
                problems.append("\(name) at \(p.x),\(p.y), want \(place.0),\(place.1)")
            }
        }
    }
    // The window takes Finder's defaults of the moment: a builder whose
    // windows show a tab bar would hand it to everybody, and the icons would
    // stand lower than the picture expects. Switch the bars off in place.
    let bars = ["ShowTabView", "ShowToolbar", "ShowStatusBar", "ShowPathbar", "ShowSidebar", "ContainerShowSidebar"]
    if fix {
        for bar in switchOff(&raw, code: "bwsp", keys: Set(bars)) { moved.append("\(bar) off") }
    }
    let window = plist(raw, "bwsp") ?? [:]
    let view = plist(raw, "icvp") ?? [:]
    for bar in bars where (window[bar] as? Bool) == true {
        problems.append("the window has \(bar) on")
    }
    if view["backgroundImageAlias"] == nil { problems.append("no backdrop stored for the window") }
    if (view["iconSize"] as? Double).map({ Int($0) }) != Int(iconSize) {
        problems.append("icon size \(view["iconSize"] ?? "none"), want \(Int(iconSize))")
    }
    if fix && !moved.isEmpty { try! Data(raw).write(to: url) }
    let placed = got.filter { want[$0.key] != nil }.map { "\($0.key) \($0.value.x),\($0.value.y)" }.sorted()
    print("layout: \(placed.joined(separator: ", ")); window \(window["WindowBounds"] ?? "?"), "
          + "icons \(view["iconSize"] ?? "?") pt, names \(view["textSize"] ?? "?") pt"
          + (moved.isEmpty ? "" : "; fixed: " + moved.joined(separator: "; ")))
    if !problems.isEmpty {
        print("dmg_window: the layout is not as planned:\n  " + problems.joined(separator: "\n  "))
        exit(1)
    }
    exit(0)
}

// MARK: Drawing

let mock = args.count > 2 && args[1] == "--mock"
guard args.count > 1 else { print("usage: see the head of this file"); exit(2) }
let output = mock ? args[2] : args[1]
let scale: CGFloat = mock ? 2 : (args.count > 2 ? CGFloat(Double(args[2]) ?? 1) : 1)
let space = CGColorSpace(name: CGColorSpace.sRGB)!
func canvas(_ w: Int, _ h: Int) -> CGContext {
    CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 0, space: space, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
}
func srgb(_ r: CGFloat, _ g: CGFloat, _ b: CGFloat, _ a: CGFloat = 1) -> CGColor { CGColor(srgbRed: r, green: g, blue: b, alpha: a) }
/// The same numbers every time: the picture must not change from one build to the next.
struct Dice: RandomNumberGenerator {
    var s: UInt64 = 4
    mutating func next() -> UInt64 { s &+= 0x9E3779B97F4A7C15; var z = s; z = (z ^ (z >> 30)) &* 0xBF58476D1CE4E5B9; z = (z ^ (z >> 27)) &* 0x94D049BB133111EB; return z ^ (z >> 31) }
}
var dice = Dice()
func roll(_ a: CGFloat, _ b: CGFloat) -> CGFloat { CGFloat.random(in: a...b, using: &dice) }

let ctx = canvas(Int(width * scale), Int(height * scale))
ctx.interpolationQuality = .high
ctx.scaleBy(x: scale, y: scale)
ctx.translateBy(x: 0, y: height)
ctx.scaleBy(x: 1, y: -1)

// A wall of a tomb: courses of dark stone, each block with a lit upper and a shaded lower edge.
ctx.setFillColor(srgb(0.045, 0.042, 0.040))
ctx.fill(CGRect(x: 0, y: 0, width: width, height: height))
var top: CGFloat = -14
while top < height {
    let course = roll(50, 66)
    var left = -roll(10, 90)
    while left < width {
        let long = roll(84, 158), tone = roll(0.125, 0.185), warm = roll(0.90, 0.97)
        let block = CGRect(x: left + 1.5, y: top + 1.5, width: long - 3, height: course - 3)
        let shape = CGPath(roundedRect: block, cornerWidth: 4, cornerHeight: 4, transform: nil)
        ctx.saveGState()
        ctx.addPath(shape); ctx.clip()
        ctx.setFillColor(srgb(tone, tone * (warm + 0.03), tone * warm)); ctx.fill(block)
        for _ in 0..<70 {       // the grain of the stone
            let r = roll(0.4, 2.2), light = roll(0, 1) > 0.5
            ctx.setFillColor(light ? srgb(1, 0.95, 0.85, roll(0.01, 0.05)) : srgb(0, 0, 0, roll(0.04, 0.16)))
            ctx.fillEllipse(in: CGRect(x: roll(block.minX, block.maxX), y: roll(block.minY, block.maxY), width: r * 2, height: r * roll(0.8, 2)))
        }
        ctx.setLineWidth(1.4)
        ctx.setStrokeColor(srgb(1, 0.92, 0.78, 0.13)); ctx.move(to: CGPoint(x: block.minX + 3, y: block.minY + 0.8)); ctx.addLine(to: CGPoint(x: block.maxX - 3, y: block.minY + 0.8)); ctx.strokePath()
        ctx.setStrokeColor(srgb(0, 0, 0, 0.45)); ctx.move(to: CGPoint(x: block.minX + 3, y: block.maxY - 0.8)); ctx.addLine(to: CGPoint(x: block.maxX - 3, y: block.maxY - 0.8)); ctx.strokePath()
        ctx.restoreGState()
        left += long
    }
    top += course
}
/// Light of a torch outside the picture, or shadow.
func glow(_ c: CGPoint, _ radius: CGFloat, _ color: CGColor, _ mode: CGBlendMode = .normal) {
    let g = CGGradient(colorsSpace: space, colors: [color, color.copy(alpha: 0)!] as CFArray, locations: [0, 1])!
    ctx.saveGState(); ctx.setBlendMode(mode)
    ctx.drawRadialGradient(g, startCenter: c, startRadius: 0, endCenter: c, endRadius: radius, options: [])
    ctx.restoreGState()
}
glow(CGPoint(x: -10, y: 120), 420, srgb(1.0, 0.60, 0.22, 0.42), .screen)
glow(CGPoint(x: windowWidth + 10, y: 120), 420, srgb(1.0, 0.60, 0.22, 0.42), .screen)
glow(CGPoint(x: windowWidth / 2, y: 60), 300, srgb(0, 0, 0, 0.40))
let shade = CGGradient(colorsSpace: space, colors: [srgb(0, 0, 0, 0), srgb(0.02, 0.018, 0.015, 0.90)] as CFArray, locations: [0, 1])!
ctx.drawLinearGradient(shade, start: CGPoint(x: 0, y: 250), end: CGPoint(x: 0, y: 350), options: [.drawsAfterEndLocation])

// The plates of the names: sandstone, light enough for black letters and dark enough for white ones.
for icon in [appIcon, applicationsIcon] {
    let plate = CGRect(x: icon.x - plateWidth / 2, y: labelY - plateHeight / 2, width: plateWidth, height: plateHeight)
    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -2 * scale), blur: 6 * scale, color: srgb(0, 0, 0, 0.8))
    ctx.addPath(CGPath(roundedRect: plate, cornerWidth: 5, cornerHeight: 5, transform: nil))
    ctx.setFillColor(srgb(0.55, 0.47, 0.35)); ctx.fillPath()
    ctx.restoreGState()
    ctx.addPath(CGPath(roundedRect: plate.insetBy(dx: 0.75, dy: 0.75), cornerWidth: 4.5, cornerHeight: 4.5, transform: nil))
    ctx.setStrokeColor(srgb(0.86, 0.75, 0.55, 0.8)); ctx.setLineWidth(1.2); ctx.strokePath()
}

let gold = srgb(0.96, 0.80, 0.47)
func attributed(_ s: String, _ font: NSFont, _ color: CGColor, _ kern: CGFloat = 0) -> NSAttributedString {
    NSAttributedString(string: s, attributes: [.font: font, .foregroundColor: NSColor(cgColor: color)!, .kern: kern])
}
/// One line, centred on x.
func text(_ s: String, _ font: NSFont, _ color: CGColor, x: CGFloat, baseline y: CGFloat, kern: CGFloat = 0, blur: CGFloat = 5) {
    let line = CTLineCreateWithAttributedString(attributed(s, font, color, kern))
    let w = CGFloat(CTLineGetTypographicBounds(line, nil, nil, nil)) - kern
    if w > windowWidth - 40 { print("dmg_window: too wide (\(Int(w))): \(s)"); exit(1) }
    ctx.saveGState()
    ctx.setShadow(offset: .zero, blur: blur * scale, color: srgb(0, 0, 0, 1))
    ctx.translateBy(x: x - w / 2, y: y); ctx.scaleBy(x: 1, y: -1); ctx.textPosition = .zero
    CTLineDraw(line, ctx)
    ctx.restoreGState()
}
/// A paragraph in centred lines of at most `limit` points; returns the last baseline.
func paragraph(_ s: String, _ font: NSFont, _ color: CGColor, limit: CGFloat, baseline: CGFloat, step: CGFloat) -> CGFloat {
    var lines = [""]
    for word in s.split(separator: " ") {
        let longer = lines.last!.isEmpty ? String(word) : lines.last! + " " + word
        if attributed(longer, font, color).size().width > limit { lines.append(String(word)) } else { lines[lines.count - 1] = longer }
    }
    for (k, line) in lines.enumerated() { text(line, font, color, x: windowWidth / 2, baseline: baseline + CGFloat(k) * step, blur: 3) }
    return baseline + CGFloat(lines.count - 1) * step
}

// The name in the app's own capitals (Cinzel, SIL OFL 1.1).
CTFontManagerRegisterFontsForURL(manager.appendingPathComponent("Resources/fonts/Cinzel.ttf") as CFURL, .process, nil)
guard let cinzel = NSFont(name: "Cinzel-Bold", size: 46) ?? NSFont(name: "Cinzel-Regular", size: 46) else { print("dmg_window: no Cinzel"); exit(1) }
text("Tomb4Ever", cinzel, gold, x: windowWidth / 2, baseline: 74, kern: 2, blur: 12)
text("Classic Tomb Raider custom levels, native on your Mac", .systemFont(ofSize: 15, weight: .medium), srgb(1, 1, 1, 0.92), x: windowWidth / 2, baseline: 102)

// From the app to the Applications folder.
let from = appIcon.x + iconSize / 2 + 34, to = applicationsIcon.x - iconSize / 2 - 34, arrowY = appIcon.y - 4
ctx.saveGState()
ctx.setShadow(offset: .zero, blur: 8 * scale, color: srgb(1, 0.6, 0.2, 0.8))
ctx.setStrokeColor(gold); ctx.setLineWidth(3.5); ctx.setLineCap(.round); ctx.setLineJoin(.round)
ctx.move(to: CGPoint(x: from, y: arrowY)); ctx.addLine(to: CGPoint(x: to, y: arrowY))
ctx.move(to: CGPoint(x: to - 14, y: arrowY - 12)); ctx.addLine(to: CGPoint(x: to, y: arrowY)); ctx.addLine(to: CGPoint(x: to - 14, y: arrowY + 12))
ctx.strokePath()
ctx.restoreGState()
text("drag to install", .systemFont(ofSize: 13, weight: .medium), srgb(1, 1, 1, 0.92), x: (from + to) / 2, baseline: arrowY + 30)

// The first start: the app is signed ad hoc, macOS blocks a downloaded copy once.
text("The first time, macOS blocks the app: it is not signed with an Apple developer certificate.", .systemFont(ofSize: 12.5, weight: .semibold), gold,
     x: windowWidth / 2, baseline: 341)
text("Open it once, then allow it under System Settings › Privacy & Security › Open Anyway.", .systemFont(ofSize: 12.5, weight: .medium), srgb(1, 1, 1, 0.95),
     x: windowWidth / 2, baseline: 361)

// Whose Tomb Raider is: the one wording (Notice.swift).
let source = (try? String(contentsOf: manager.appendingPathComponent("Sources/T4PCore/Notice.swift"), encoding: .utf8)) ?? ""
let notice = source.components(separatedBy: "public static let ownership").last!.components(separatedBy: "\"").enumerated().filter { $0.offset % 2 == 1 }.map(\.element).joined()
guard notice.hasPrefix("The original game"), notice.hasSuffix("companies.") else { print("dmg_window: cannot read the notice"); exit(1) }
let last = paragraph("An unofficial fan project, free of charge. " + notice, .systemFont(ofSize: 10.5), srgb(1, 1, 1, 0.74), limit: 590, baseline: 394, step: 15)
guard last <= windowHeight - 44 else { print("dmg_window: the notice runs into the tab bar (\(last))"); exit(1) }

func save(_ image: CGImage) {
    do { try NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: output)) } catch { print(error.localizedDescription); exit(1) }
    print("\(output)  \(image.width) x \(image.height)")
}
let picture = ctx.makeImage()!
guard mock else { save(picture); exit(0) }

// Two windows side by side: light mode, and dark mode with a tab bar (40 points less at the bottom).
let w = Int(windowWidth * 2), h = Int(windowHeight * 2), sheet = canvas(2 * w + 40, h)
sheet.setFillColor(srgb(0.5, 0.5, 0.5)); sheet.fill(CGRect(x: 0, y: 0, width: 2 * w + 40, height: h))
NSGraphicsContext.current = NSGraphicsContext(cgContext: sheet, flipped: false)
for (k, letters) in [NSColor.black, NSColor.white].enumerated() {
    let seen = k == 0 ? h : h - 80, x = CGFloat(k * (w + 40))
    sheet.draw(picture.cropping(to: CGRect(x: 0, y: 0, width: w, height: seen))!, in: CGRect(x: x, y: CGFloat(h - seen), width: CGFloat(w), height: CGFloat(seen)))
    for (icon, at, name) in [(NSImage(contentsOf: manager.appendingPathComponent("Resources/AppIcon.icns"))!, appIcon, "Tomb4Ever"),
                             (NSWorkspace.shared.icon(forFile: "/Applications"), applicationsIcon, "Applications")] {
        let s = iconSize * 2
        icon.draw(in: NSRect(x: x + at.x * 2 - s / 2, y: CGFloat(h) - at.y * 2 - s / 2, width: s, height: s))
        let label = NSAttributedString(string: name, attributes: [.font: NSFont.systemFont(ofSize: textSize * 2), .foregroundColor: letters]), size = label.size()
        label.draw(at: NSPoint(x: x + at.x * 2 - size.width / 2, y: CGFloat(h) - labelY * 2 - size.height / 2))
    }
}
save(sheet.makeImage()!)
