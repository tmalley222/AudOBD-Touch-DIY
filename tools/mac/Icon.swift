// Draw the AudOBD gauge mark at each native Finder icon size.
import AppKit

let folder = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
for size in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let pixels = size * scale
        let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: pixels, pixelsHigh: pixels,
            bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
            colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
        NSGraphicsContext.saveGraphicsState()
        let graphics = NSGraphicsContext(bitmapImageRep: bitmap)!
        NSGraphicsContext.current = graphics
        let factor = CGFloat(pixels) / 256
        graphics.cgContext.scaleBy(x: factor, y: factor)
        let bezel = NSBezierPath(roundedRect: NSRect(x: 24, y: 24, width: 208, height: 208), xRadius: 50, yRadius: 50)
        NSGradient(starting: NSColor(white: 0.145, alpha: 1), ending: NSColor(white: 0.025, alpha: 1))!
            .draw(in: bezel, angle: -90)
        NSColor(white: 0.35, alpha: 0.52).setStroke()
        bezel.lineWidth = 1.5
        bezel.stroke()
        let dial = NSBezierPath()
        dial.appendArc(withCenter: NSPoint(x: 128, y: 95), radius: 65, startAngle: 180, endAngle: 0, clockwise: true)
        dial.lineCapStyle = .round
        dial.lineWidth = 20
        NSColor(white: 0.97, alpha: 1).setStroke()
        dial.stroke()
        let needle = NSBezierPath()
        needle.move(to: NSPoint(x: 128, y: 95))
        needle.line(to: NSPoint(x: 167, y: 148))
        needle.lineWidth = 21
        needle.lineCapStyle = .round
        NSColor(srgbRed: 1, green: 0.16, blue: 0.25, alpha: 1).setStroke()
        needle.stroke()
        NSGraphicsContext.restoreGraphicsState()
        let suffix = scale == 1 ? "" : "@2x"
        let name = "icon_\(size)x\(size)\(suffix).png"
        try bitmap.representation(using: .png, properties: [:])!.write(to: folder.appendingPathComponent(name))
    }
}
