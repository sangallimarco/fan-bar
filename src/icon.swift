// Draws the app icon. Usage: icon <folder.iconset>   (build.sh turns the folder into an .icns)
import AppKit

func draw(_ px: Int) -> Data {
    let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: px, pixelsHigh: px, bitsPerSample: 8, samplesPerPixel: 4,
                               hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
    let ctx = NSGraphicsContext.current!.cgContext
    ctx.scaleBy(x: CGFloat(px) / 1024, y: CGFloat(px) / 1024)   // everything below is on a 1024 grid

    let plate = NSBezierPath(roundedRect: NSRect(x: 100, y: 100, width: 824, height: 824), xRadius: 186, yRadius: 186)
    NSGradient(starting: NSColor(red: 0.16, green: 0.78, blue: 0.86, alpha: 1),
               ending: NSColor(red: 0.05, green: 0.27, blue: 0.62, alpha: 1))!.draw(in: plate, angle: -90)

    ctx.translateBy(x: 512, y: 512)
    NSColor.white.withAlphaComponent(0.16).setFill()
    NSBezierPath(ovalIn: NSRect(x: -345, y: -345, width: 690, height: 690)).fill()

    let blade = NSBezierPath()                                  // one swept blade, pointing up
    blade.move(to: NSPoint(x: -38, y: 60))
    blade.curve(to: NSPoint(x: -75, y: 292), controlPoint1: NSPoint(x: -120, y: 130), controlPoint2: NSPoint(x: -135, y: 225))
    blade.curve(to: NSPoint(x: 150, y: 250), controlPoint1: NSPoint(x: -20, y: 335), controlPoint2: NSPoint(x: 100, y: 315))
    blade.curve(to: NSPoint(x: 48, y: 50), controlPoint1: NSPoint(x: 165, y: 200), controlPoint2: NSPoint(x: 60, y: 150))
    blade.close()
    NSColor.white.setFill()
    for _ in 0..<5 {
        blade.fill()
        ctx.rotate(by: .pi * 2 / 5)
    }
    NSBezierPath(ovalIn: NSRect(x: -84, y: -84, width: 168, height: 168)).fill()
    NSColor(red: 0.07, green: 0.40, blue: 0.70, alpha: 1).setFill()
    NSBezierPath(ovalIn: NSRect(x: -40, y: -40, width: 80, height: 80)).fill()
    NSGraphicsContext.restoreGraphicsState()
    return rep.representation(using: .png, properties: [:])!
}

let folder = URL(fileURLWithPath: CommandLine.arguments[1])
try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
for size in [16, 32, 128, 256, 512] {
    try draw(size).write(to: folder.appendingPathComponent("icon_\(size)x\(size).png"))
    try draw(size * 2).write(to: folder.appendingPathComponent("icon_\(size)x\(size)@2x.png"))
}
