// Makes the app's icon from a square picture: the picture on Apple's rounded plate, with the plate's shadow and
// a soft light along its edge. Writes an .iconset folder (for `iconutil -c icns`) or one PNG.
//
//   swift manager/tools/make_icon_from_picture.swift <picture> <output.iconset> [zoom] [dx] [dy]
//   swift manager/tools/make_icon_from_picture.swift <picture> <file.png> <pixels> [zoom] [dx] [dy]
//
// zoom: 1 = the whole picture on the plate, 1.2 = its middle enlarged; dx, dy: the middle moved, in parts of the
// picture's width (0.05 = a twentieth to the right / up).
import AppKit
import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers

let space = CGColorSpace(name: CGColorSpace.sRGB)!
let arguments = CommandLine.arguments
guard arguments.count >= 3, let source = CGImageSourceCreateWithURL(URL(fileURLWithPath: arguments[1]) as CFURL, nil),
      let picture = CGImageSourceCreateImageAtIndex(source, 0, nil) else {
    FileHandle.standardError.write(Data("usage: make_icon_from_picture.swift <picture> <output.iconset | file.png pixels> [zoom] [dx] [dy]\n".utf8))
    exit(2)
}
let out = URL(fileURLWithPath: arguments[2])
let single = out.pathExtension.lowercased() == "png"
let rest = Array(arguments.dropFirst(single ? 4 : 3)).compactMap { Double($0) }
let zoom = rest.count > 0 ? rest[0] : 1, dx = rest.count > 1 ? rest[1] : 0, dy = rest.count > 2 ? rest[2] : 0

func png(_ pixels: Int) -> Data {
    let s = CGFloat(pixels)
    let ctx = CGContext(data: nil, width: pixels, height: pixels, bitsPerComponent: 8, bytesPerRow: 0, space: space,
                        bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    ctx.interpolationQuality = .high
    let plate = CGRect(x: s * 0.098, y: s * 0.098, width: s * 0.804, height: s * 0.804)
    let shape = CGPath(roundedRect: plate, cornerWidth: s * 0.181, cornerHeight: s * 0.181, transform: nil)
    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -s * 0.012), blur: s * 0.03, color: CGColor(gray: 0, alpha: 0.42))
    ctx.addPath(shape)
    ctx.setFillColor(CGColor(gray: 0.08, alpha: 1))
    ctx.fillPath()
    ctx.restoreGState()
    ctx.saveGState()
    ctx.addPath(shape)
    ctx.clip()
    let side = plate.width * zoom
    ctx.draw(picture, in: CGRect(x: plate.midX - side / 2 - dx * side, y: plate.midY - side / 2 - dy * side, width: side, height: side))
    ctx.addPath(shape)
    ctx.setStrokeColor(CGColor(gray: 1, alpha: 0.12))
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
    for (name, pixels) in [("16x16", 16), ("16x16@2x", 32), ("32x32", 32), ("32x32@2x", 64), ("128x128", 128), ("128x128@2x", 256),
                           ("256x256", 256), ("256x256@2x", 512), ("512x512", 512), ("512x512@2x", 1024)] {
        try png(pixels).write(to: out.appendingPathComponent("icon_\(name).png"))
    }
}
