// The pictures of README.md, put together from screenshots (CoreGraphics; `swift manager/tools/readme_images.swift ...`):
//
//   window <in.png> <out.png>                      an app window as the app draws itself: round corners and a soft shadow
//   scenes <out.png> <columns> <file[:y]> ...      scenes from games as a grid of 20:9 pictures; y = where the strip begins (0...1, default 0.5)
//
// Both leave the ground transparent, so the pictures sit well on GitHub's light and dark pages. Then: cwebp -q 84 out.png -o Images/name.webp
import AppKit

func load(_ path: String) -> CGImage {
    guard let source = CGImageSourceCreateWithURL(URL(fileURLWithPath: path) as CFURL, nil),
          let image = CGImageSourceCreateImageAtIndex(source, 0, nil) else { print("cannot read \(path)"); exit(1) }
    return image
}
func canvas(_ width: Int, _ height: Int) -> CGContext {
    let context = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    context.interpolationQuality = .high
    return context
}
func save(_ context: CGContext, _ path: String) {
    let data = NSBitmapImageRep(cgImage: context.makeImage()!).representation(using: .png, properties: [:])!
    do { try data.write(to: URL(fileURLWithPath: path)) } catch { print(error.localizedDescription); exit(1) }
    print("\(path)  \(context.width) x \(context.height)")
}
func rounded(_ rect: CGRect, _ radius: CGFloat) -> CGPath { CGPath(roundedRect: rect, cornerWidth: radius, cornerHeight: radius, transform: nil) }

let arguments = CommandLine.arguments
switch arguments.count > 1 ? arguments[1] : "" {
case "window" where arguments.count == 4:
    let image = load(arguments[2]), side = 56, top = 36, bottom = 76
    let context = canvas(image.width + 2 * side, image.height + top + bottom)
    let frame = CGRect(x: side, y: bottom, width: image.width, height: image.height), shape = rounded(frame, 30)
    context.saveGState()
    context.setShadow(offset: CGSize(width: 0, height: -18), blur: 50, color: CGColor(gray: 0, alpha: 0.5))
    context.addPath(shape); context.setFillColor(CGColor(gray: 0.1, alpha: 1)); context.fillPath()
    context.restoreGState()
    context.saveGState()
    context.addPath(shape); context.clip(); context.draw(image, in: frame)
    context.restoreGState()
    context.addPath(rounded(frame.insetBy(dx: 1, dy: 1), 29)); context.setStrokeColor(CGColor(gray: 1, alpha: 0.22)); context.setLineWidth(2); context.strokePath()
    save(context, arguments[3])
case "scenes" where arguments.count > 4:
    let columns = Int(arguments[3]) ?? 2, files = arguments[4...], width = 920, height = 414, gap = 20
    let rows = (files.count + columns - 1) / columns
    let context = canvas(columns * width + (columns - 1) * gap, rows * height + (rows - 1) * gap)
    for (i, text) in files.enumerated() {
        let parts = text.split(separator: ":"), image = load(String(parts[0])), from = parts.count > 1 ? Double(parts[1]) ?? 0.5 : 0.5
        let strip = Double(image.width) * Double(height) / Double(width)
        let cut = image.cropping(to: CGRect(x: 0, y: (Double(image.height) - strip) * from, width: Double(image.width), height: strip))!
        let frame = CGRect(x: (i % columns) * (width + gap), y: context.height - (i / columns) * (height + gap) - height, width: width, height: height)
        context.saveGState(); context.addPath(rounded(frame, 18)); context.clip(); context.draw(cut, in: frame); context.restoreGState()
    }
    save(context, arguments[2])
default:
    print("window <in.png> <out.png> | scenes <out.png> <columns> <file[:y]> ..."); exit(2)
}
