// Makes an icon of the simplest kind from a picture that holds a dark figure on a lighter ground: the figure is cut
// out as a black silhouette and set, with a whitish halo, on a grey plate of Apple's rounded shape.
//
//   swift manager/tools/make_icon_silhouette.swift <picture> <output.iconset> [key=value ...]
//   swift manager/tools/make_icon_silhouette.swift <picture> <file.png> <pixels> [key=value ...]
//
// keys (all optional):
//   threshold=0.16      a pixel darker than this (luminance 0..1) belongs to the figure
//   rect=x0,y0,x1,y1    only this part of the picture is searched (fractions, y from the top) - to leave a dark frame out
//   fill=0.84           the figure's height (or width, if that is reached first) as a part of the plate's
//   dx=0 dy=0           the figure moved right / up, in parts of the plate
//   top=0.60 bottom=0.40   the plate's grey at its top and bottom
//   halo=0.045          the halo's reach as a part of the plate
//   glow=3              how often the halo is laid down (its strength)
//   disc=0              above 0: a round disc of light of this radius (part of the plate) behind the figure
//   figure=0.03         the figure's grey (0 = black)
//   holes=0.5           light spots enclosed by the figure are closed up to this size (per cent of the figure; 0 = none)
// Only the largest dark shape and shapes of at least 3 % of its area are kept, so specks and carvings fall away.
import AppKit
import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers

let space = CGColorSpace(name: CGColorSpace.sRGB)!
let arguments = CommandLine.arguments
guard arguments.count >= 3, let source = CGImageSourceCreateWithURL(URL(fileURLWithPath: arguments[1]) as CFURL, nil),
      let picture = CGImageSourceCreateImageAtIndex(source, 0, nil) else {
    FileHandle.standardError.write(Data("usage: make_icon_silhouette.swift <picture> <output.iconset | file.png pixels> [key=value ...]\n".utf8))
    exit(2)
}
let out = URL(fileURLWithPath: arguments[2])
let single = out.pathExtension.lowercased() == "png"
var options: [String: String] = [:]
for argument in arguments.dropFirst(3) {
    let parts = argument.split(separator: "=", maxSplits: 1).map(String.init)
    if parts.count == 2 { options[parts[0]] = parts[1] }
}
func number(_ key: String, _ standard: Double) -> Double { options[key].flatMap(Double.init) ?? standard }
let threshold = number("threshold", 0.16), fill = number("fill", 0.84), dx = number("dx", 0), dy = number("dy", 0)
let top = number("top", 0.60), bottom = number("bottom", 0.40), halo = number("halo", 0.045), glow = Int(number("glow", 3))
let disc = number("disc", 0), figureGrey = number("figure", 0.03)
let rect = (options["rect"] ?? "0,0,1,1").split(separator: ",").compactMap { Double($0) }
guard rect.count == 4 else { FileHandle.standardError.write(Data("rect needs four numbers\n".utf8)); exit(2) }

// 1. the picture's pixels
let w = picture.width, h = picture.height
var pixels = [UInt8](repeating: 0, count: w * h * 4)
let reader = CGContext(data: &pixels, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: space,
                       bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
reader.draw(picture, in: CGRect(x: 0, y: 0, width: w, height: h))      // row 0 of the buffer is the picture's top row
func luminance(_ x: Int, _ y: Int) -> Double {
    let i = (y * w + x) * 4
    return (0.2126 * Double(pixels[i]) + 0.7152 * Double(pixels[i + 1]) + 0.0722 * Double(pixels[i + 2])) / 255
}

// 2. the dark shapes, by flood fill
let x0 = max(0, Int(rect[0] * Double(w))), x1 = min(w, Int(rect[2] * Double(w)))
let y0 = max(0, Int(rect[1] * Double(h))), y1 = min(h, Int(rect[3] * Double(h)))
var label = [Int32](repeating: 0, count: w * h)
var areas: [Int] = [0]
var stack: [Int] = []
for y in y0..<y1 {
    for x in x0..<x1 where label[y * w + x] == 0 && luminance(x, y) < threshold {
        let id = Int32(areas.count)
        var area = 0
        label[y * w + x] = id
        stack.append(y * w + x)
        while let p = stack.popLast() {
            area += 1
            let px = p % w, py = p / w
            for (nx, ny) in [(px + 1, py), (px - 1, py), (px, py + 1), (px, py - 1)]
            where nx >= x0 && nx < x1 && ny >= y0 && ny < y1 && label[ny * w + nx] == 0 && luminance(nx, ny) < threshold {
                label[ny * w + nx] = id
                stack.append(ny * w + nx)
            }
        }
        areas.append(area)
    }
}
guard let largest = areas.max(), largest > 0 else { FileHandle.standardError.write(Data("no dark shape found\n".utf8)); exit(1) }
var kept = areas.map { $0 * 100 >= largest * 3 }
kept[0] = false

// 2b. small light spots enclosed by the figure (a braid's highlights, a belt) are closed
let holeLimit = Int(Double(largest) * number("holes", 0.5) / 100)
if holeLimit > 0 {
    var seen = [Bool](repeating: false, count: w * h)
    for y in y0..<y1 {
        for x in x0..<x1 where !seen[y * w + x] && !kept[Int(label[y * w + x])] {
            var members: [Int] = [], open = false
            seen[y * w + x] = true
            stack.append(y * w + x)
            while let p = stack.popLast() {
                members.append(p)
                let px = p % w, py = p / w
                if px == x0 || px == x1 - 1 || py == y0 || py == y1 - 1 { open = true }
                for (nx, ny) in [(px + 1, py), (px - 1, py), (px, py + 1), (px, py - 1)]
                where nx >= x0 && nx < x1 && ny >= y0 && ny < y1 && !seen[ny * w + nx] && !kept[Int(label[ny * w + nx])] {
                    seen[ny * w + nx] = true
                    stack.append(ny * w + nx)
                }
            }
            if !open && members.count <= holeLimit { for p in members { label[p] = Int32(areas.firstIndex(of: largest)!) } }
        }
    }
}

// 3. the figure as a picture of its own: its grey, with a soft edge from the picture's own shading
var minX = w, maxX = 0, minY = h, maxY = 0
for y in y0..<y1 { for x in x0..<x1 where kept[Int(label[y * w + x])] {
    minX = min(minX, x); maxX = max(maxX, x); minY = min(minY, y); maxY = max(maxY, y)
} }
let margin = 2
minX = max(0, minX - margin); minY = max(0, minY - margin); maxX = min(w - 1, maxX + margin); maxY = min(h - 1, maxY + margin)
let fw = maxX - minX + 1, fh = maxY - minY + 1
var cut = [UInt8](repeating: 0, count: fw * fh * 4)
let soft = 0.10
let grey = UInt8(max(0, min(255, figureGrey * 255)))
for y in minY...maxY { for x in minX...maxX {
    var near = false
    for (nx, ny) in [(x, y), (x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    where nx >= 0 && nx < w && ny >= 0 && ny < h && kept[Int(label[ny * w + nx])] { near = true }
    guard near else { continue }
    let inside = kept[Int(label[y * w + x])]
    let alpha = inside ? 1.0 : max(0, min(1, (threshold + soft - luminance(x, y)) / soft))
    let i = ((y - minY) * fw + (x - minX)) * 4
    let a = UInt8(alpha * 255)
    cut[i] = UInt8(Int(grey) * Int(a) / 255); cut[i + 1] = cut[i]; cut[i + 2] = cut[i]; cut[i + 3] = a
} }
let figure = CGContext(data: &cut, width: fw, height: fh, bitsPerComponent: 8, bytesPerRow: fw * 4, space: space,
                       bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!.makeImage()!

func png(_ size: Int) -> Data {
    let s = CGFloat(size)
    let ctx = CGContext(data: nil, width: size, height: size, bitsPerComponent: 8, bytesPerRow: 0, space: space,
                        bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    ctx.interpolationQuality = .high
    let plate = CGRect(x: s * 0.098, y: s * 0.098, width: s * 0.804, height: s * 0.804)
    let shape = CGPath(roundedRect: plate, cornerWidth: s * 0.181, cornerHeight: s * 0.181, transform: nil)
    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -s * 0.012), blur: s * 0.03, color: CGColor(gray: 0, alpha: 0.42))
    ctx.addPath(shape)
    ctx.setFillColor(CGColor(gray: CGFloat(bottom), alpha: 1))
    ctx.fillPath()
    ctx.restoreGState()
    ctx.saveGState()
    ctx.addPath(shape)
    ctx.clip()
    let gradient = CGGradient(colorsSpace: space, colors: [CGColor(gray: CGFloat(top), alpha: 1), CGColor(gray: CGFloat(bottom), alpha: 1)] as CFArray,
                              locations: [0, 1])!
    ctx.drawLinearGradient(gradient, start: CGPoint(x: plate.midX, y: plate.maxY), end: CGPoint(x: plate.midX, y: plate.minY), options: [])
    let scale = min(plate.height * fill / CGFloat(fh), plate.width * fill / CGFloat(fw))
    let size = CGSize(width: CGFloat(fw) * scale, height: CGFloat(fh) * scale)
    let place = CGRect(x: plate.midX - size.width / 2 + dx * plate.width, y: plate.midY - size.height / 2 + dy * plate.height,
                       width: size.width, height: size.height)
    if disc > 0 {
        let r = plate.width * disc
        let light = CGGradient(colorsSpace: space, colors: [CGColor(gray: 1, alpha: 0.95), CGColor(gray: 1, alpha: 0.85), CGColor(gray: 1, alpha: 0)] as CFArray,
                               locations: [0, 0.82, 1])!
        ctx.drawRadialGradient(light, startCenter: CGPoint(x: place.midX, y: place.midY), startRadius: 0,
                               endCenter: CGPoint(x: place.midX, y: place.midY), endRadius: r, options: [])
    }
    for _ in 0..<max(0, glow) {
        ctx.saveGState()
        ctx.setShadow(offset: .zero, blur: plate.width * halo, color: CGColor(gray: 1, alpha: 0.9))
        ctx.draw(figure, in: place)
        ctx.restoreGState()
    }
    ctx.draw(figure, in: place)
    ctx.addPath(shape)
    ctx.setStrokeColor(CGColor(gray: 1, alpha: 0.14))
    ctx.setLineWidth(max(1, s * 0.004))
    ctx.strokePath()
    ctx.restoreGState()
    let data = NSMutableData()
    let destination = CGImageDestinationCreateWithData(data, UTType.png.identifier as CFString, 1, nil)!
    CGImageDestinationAddImage(destination, ctx.makeImage()!, nil)
    CGImageDestinationFinalize(destination)
    return data as Data
}

if single {
    try png(Int(arguments[3]) ?? 512).write(to: out)
} else {
    try FileManager.default.createDirectory(at: out, withIntermediateDirectories: true)
    for (name, size) in [("16x16", 16), ("16x16@2x", 32), ("32x32", 32), ("32x32@2x", 64), ("128x128", 128), ("128x128@2x", 256),
                         ("256x256", 256), ("256x256@2x", 512), ("512x512", 512), ("512x512@2x", 1024)] {
        try png(size).write(to: out.appendingPathComponent("icon_\(name).png"))
    }
}
