import AppKit

// The app and Applications alias are Finder icons. Only the instructions
// and arrow are drawn into the disk's background at 1x and 2x.
for scale in [1, 2] {
    let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 620 * scale, pixelsHigh: 374 * scale,
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
        colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    let ctx = NSGraphicsContext(bitmapImageRep: bitmap)!
    NSGraphicsContext.current = ctx
    ctx.cgContext.scaleBy(x: CGFloat(scale), y: CGFloat(scale))
    let bounds = NSRect(x: 0, y: 0, width: 620, height: 374)
    NSGradient(starting: NSColor(calibratedRed: 0.91, green: 0.94, blue: 0.98, alpha: 1),
               ending: .white)!.draw(in: bounds, angle: 90)
    func centered(_ text: String, y: CGFloat, size: CGFloat, weight: NSFont.Weight, color: NSColor) {
        let attr: [NSAttributedString.Key: Any] = [.font: NSFont.systemFont(ofSize: size, weight: weight),
                                                  .foregroundColor: color]
        let s = text as NSString
        s.draw(at: NSPoint(x: (620 - s.size(withAttributes: attr).width) / 2, y: y), withAttributes: attr)
    }
    centered("AudOBD Flasher", y: 303, size: 28, weight: .bold, color: NSColor(white: 0.09, alpha: 1))
    centered("Drag the app into Applications.", y: 273, size: 16, weight: .regular, color: NSColor(white: 0.29, alpha: 1))
    let arrow = NSBezierPath()
    arrow.move(to: NSPoint(x: 278, y: 184))
    arrow.line(to: NSPoint(x: 342, y: 184))
    arrow.move(to: NSPoint(x: 327, y: 199))
    arrow.line(to: NSPoint(x: 342, y: 184))
    arrow.line(to: NSPoint(x: 327, y: 169))
    arrow.lineWidth = 4
    arrow.lineCapStyle = .round
    arrow.lineJoinStyle = .round
    NSColor(calibratedRed: 0.14, green: 0.40, blue: 0.84, alpha: 1).setStroke()
    arrow.stroke()
    centered("Open AudOBD Flasher from Applications to start setup.", y: 34, size: 14,
             weight: .medium, color: NSColor(white: 0.33, alpha: 1))
    NSGraphicsContext.restoreGraphicsState()
    let file = scale == 2 ? "Install" + "@2x.png" : "Install.png"
    try bitmap.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: file))
}
