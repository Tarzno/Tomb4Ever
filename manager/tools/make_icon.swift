// Draws the app's icon - a pyramid with a lit doorway before a low sun - and writes it as an .iconset
// folder (which `iconutil -c icns` turns into AppIcon.icns) or, with one size, as a single PNG.
//
//   swift manager/tools/make_icon.swift <output.iconset>
//   swift manager/tools/make_icon.swift <file.png> <pixels>
//
// Everything is drawn here: no picture of a game, no logo and no figure is used.
import AppKit
import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers

let space = CGColorSpace(name: CGColorSpace.sRGB)!
func rgb(_ hex: UInt32, _ alpha: CGFloat = 1) -> CGColor {
    CGColor(colorSpace: space, components: [CGFloat((hex >> 16) & 255) / 255, CGFloat((hex >> 8) & 255) / 255, CGFloat(hex & 255) / 255, alpha])!
}
func gradient(_ stops: [(CGFloat, CGColor)]) -> CGGradient {
    CGGradient(colorsSpace: space, colors: stops.map(\.1) as CFArray, locations: stops.map(\.0))!
}

func draw(_ ctx: CGContext, _ pixels: Int) {
    let s = CGFloat(pixels)
    ctx.clear(CGRect(x: 0, y: 0, width: s, height: s))
    // The plate: Apple's rounded square, with room around it for its shadow.
    let plate = CGRect(x: s * 0.098, y: s * 0.098, width: s * 0.804, height: s * 0.804)
    let shape = CGPath(roundedRect: plate, cornerWidth: s * 0.181, cornerHeight: s * 0.181, transform: nil)
    ctx.saveGState()
    ctx.setShadow(offset: CGSize(width: 0, height: -s * 0.012), blur: s * 0.03, color: rgb(0x000000, 0.42))
    ctx.addPath(shape)
    ctx.setFillColor(rgb(0x1a1436))
    ctx.fillPath()
    ctx.restoreGState()

    ctx.saveGState()
    ctx.addPath(shape)
    ctx.clip()
    func p(_ x: CGFloat, _ y: CGFloat) -> CGPoint { CGPoint(x: plate.minX + x * plate.width, y: plate.minY + y * plate.height) }
    let horizon: CGFloat = 0.27

    // Sky: night above, embers at the horizon.
    ctx.drawLinearGradient(gradient([(0, rgb(0x0d1233)), (0.34, rgb(0x2c1d55)), (0.62, rgb(0x8a3558)), (0.84, rgb(0xe07a3a)), (1, rgb(0xffc56a))]),
                           start: p(0.5, 1), end: p(0.5, horizon), options: [])
    // Stars, a few, in the dark part.
    let stars: [(CGFloat, CGFloat, CGFloat)] = [(0.16, 0.86, 1.0), (0.29, 0.93, 0.7), (0.44, 0.88, 0.55), (0.71, 0.91, 0.9), (0.85, 0.83, 0.6),
                                                 (0.09, 0.72, 0.6), (0.91, 0.70, 0.75), (0.60, 0.95, 0.5), (0.78, 0.76, 0.45), (0.22, 0.77, 0.45)]
    for (x, y, size) in stars {
        let r = plate.width * 0.0065 * size
        ctx.setFillColor(rgb(0xfff4dc, 0.55 + 0.4 * size / 1.0 * 0.8))
        ctx.fillEllipse(in: CGRect(x: p(x, y).x - r, y: p(x, y).y - r, width: 2 * r, height: 2 * r))
    }
    // The sun, low behind the pyramid, with its glow.
    let sun = p(0.5, 0.47), radius = plate.width * 0.265
    ctx.drawRadialGradient(gradient([(0, rgb(0xffe9a8, 0.85)), (0.5, rgb(0xffb657, 0.38)), (1, rgb(0xff8a3c, 0))]),
                           startCenter: sun, startRadius: radius * 0.6, endCenter: sun, endRadius: radius * 2.1, options: [])
    ctx.saveGState()
    ctx.addEllipse(in: CGRect(x: sun.x - radius, y: sun.y - radius, width: 2 * radius, height: 2 * radius))
    ctx.clip()
    ctx.drawLinearGradient(gradient([(0, rgb(0xfff6cf)), (1, rgb(0xffb84e))]), start: CGPoint(x: sun.x, y: sun.y + radius),
                           end: CGPoint(x: sun.x, y: sun.y - radius), options: [])
    ctx.restoreGState()

    // The ground.
    ctx.saveGState()
    ctx.clip(to: CGRect(x: plate.minX, y: plate.minY, width: plate.width, height: plate.height * horizon))
    ctx.drawLinearGradient(gradient([(0, rgb(0x5a2f22)), (1, rgb(0x1c0f12))]), start: p(0.5, horizon), end: p(0.5, 0), options: [])
    ctx.restoreGState()

    // The pyramid: the lit face to the left, the dark one to the right.
    let apex = p(0.5, 0.80), left = p(0.105, horizon), right = p(0.895, horizon), ridge = p(0.60, horizon)
    func face(_ points: [CGPoint], _ stops: [(CGFloat, CGColor)], from: CGPoint, to: CGPoint) {
        ctx.saveGState()
        ctx.beginPath()
        ctx.addLines(between: points)
        ctx.closePath()
        ctx.clip()
        ctx.drawLinearGradient(gradient(stops), start: from, end: to, options: [.drawsBeforeStartLocation, .drawsAfterEndLocation])
        ctx.restoreGState()
    }
    face([apex, left, ridge], [(0, rgb(0xc47a3c)), (1, rgb(0x6e3a26))], from: apex, to: p(0.3, horizon))
    face([apex, ridge, right], [(0, rgb(0x5c2d2a)), (1, rgb(0x2a1620))], from: apex, to: p(0.8, horizon))
    // Courses of stone, faint.
    ctx.saveGState()
    ctx.beginPath()
    ctx.addLines(between: [apex, left, right])
    ctx.closePath()
    ctx.clip()
    ctx.setStrokeColor(rgb(0x000000, 0.13))
    ctx.setLineWidth(max(1, s * 0.0035))
    for i in 1..<9 {
        let y = horizon + (0.80 - horizon) * CGFloat(i) / 9
        ctx.move(to: p(0, y))
        ctx.addLine(to: p(1, y))
    }
    ctx.strokePath()
    ctx.restoreGState()
    // A rim of light down the lit edge.
    ctx.setStrokeColor(rgb(0xffd9a0, 0.55))
    ctx.setLineWidth(max(1, s * 0.006))
    ctx.setLineCap(.round)
    ctx.move(to: apex)
    ctx.addLine(to: left)
    ctx.strokePath()

    // The doorway, lit from inside, and its light on the sand.
    let doorCentre: CGFloat = 0.385
    let door = [p(doorCentre - 0.062, horizon), p(doorCentre - 0.046, horizon + 0.165), p(doorCentre + 0.046, horizon + 0.165), p(doorCentre + 0.062, horizon)]
    ctx.saveGState()
    ctx.setShadow(offset: .zero, blur: s * 0.05, color: rgb(0xffc24a, 0.9))
    ctx.beginPath()
    ctx.addLines(between: door)
    ctx.closePath()
    ctx.setFillColor(rgb(0xffd66e))
    ctx.fillPath()
    ctx.restoreGState()
    face(door, [(0, rgb(0xfff3c4)), (1, rgb(0xffab35))], from: p(doorCentre, horizon + 0.165), to: p(doorCentre, horizon))
    // The lintel.
    ctx.beginPath()
    ctx.addLines(between: [p(doorCentre - 0.066, horizon + 0.165), p(doorCentre - 0.060, horizon + 0.195), p(doorCentre + 0.060, horizon + 0.195), p(doorCentre + 0.066, horizon + 0.165)])
    ctx.closePath()
    ctx.setFillColor(rgb(0x3a1d1c))
    ctx.fillPath()
    ctx.saveGState()
    ctx.beginPath()
    ctx.addLines(between: [p(doorCentre - 0.062, horizon), p(doorCentre + 0.062, horizon), p(doorCentre + 0.20, 0), p(doorCentre - 0.20, 0)])
    ctx.closePath()
    ctx.clip()
    ctx.drawLinearGradient(gradient([(0, rgb(0xffcf66, 0.72)), (0.55, rgb(0xffa030, 0.22)), (1, rgb(0xffa030, 0))]), start: p(doorCentre, horizon), end: p(doorCentre, 0.02), options: [])
    ctx.restoreGState()

    // A soft light along the plate's upper edge, as Apple's icons have it.
    ctx.addPath(shape)
    ctx.setStrokeColor(rgb(0xffffff, 0.10))
    ctx.setLineWidth(max(1, s * 0.004))
    ctx.strokePath()
    ctx.restoreGState()
}

func png(_ pixels: Int) -> Data {
    let ctx = CGContext(data: nil, width: pixels, height: pixels, bitsPerComponent: 8, bytesPerRow: 0, space: space,
                        bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    ctx.interpolationQuality = .high
    draw(ctx, pixels)
    let data = NSMutableData()
    let destination = CGImageDestinationCreateWithData(data, UTType.png.identifier as CFString, 1, nil)!
    CGImageDestinationAddImage(destination, ctx.makeImage()!, nil)
    CGImageDestinationFinalize(destination)
    return data as Data
}

let arguments = CommandLine.arguments
guard arguments.count >= 2 else {
    FileHandle.standardError.write(Data("usage: make_icon.swift <output.iconset> | <file.png> <pixels>\n".utf8))
    exit(2)
}
let out = URL(fileURLWithPath: arguments[1])
if arguments.count >= 3, let pixels = Int(arguments[2]) {
    try png(pixels).write(to: out)
} else {
    try FileManager.default.createDirectory(at: out, withIntermediateDirectories: true)
    for (name, pixels) in [("16x16", 16), ("16x16@2x", 32), ("32x32", 32), ("32x32@2x", 64), ("128x128", 128), ("128x128@2x", 256),
                           ("256x256", 256), ("256x256@2x", 512), ("512x512", 512), ("512x512@2x", 1024)] {
        try png(pixels).write(to: out.appendingPathComponent("icon_\(name).png"))
    }
}
