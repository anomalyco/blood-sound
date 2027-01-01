// make_icon.swift: draws AppIcon.icns. Usage: make_icon <out.iconset>, then `iconutil -c icns`.
// An obsidian tile, a run of ivory and ebony keys, and the strip of red felt they slide under.
import AppKit

func gray(_ v: CGFloat, _ warm: CGFloat = 0.02, _ a: CGFloat = 1) -> CGColor {
    CGColor(srgbRed: v + warm * 0.6, green: v + warm * 0.1, blue: v - warm, alpha: a)
}

func ramp(_ c: CGContext, _ path: CGPath, _ colors: [CGColor], _ stops: [CGFloat], from: CGFloat, to: CGFloat) {
    c.saveGState()
    c.addPath(path)
    c.clip()
    let g = CGGradient(colorsSpace: CGColorSpace(name: CGColorSpace.sRGB)!, colors: colors as CFArray, locations: stops)!
    c.drawLinearGradient(g, start: CGPoint(x: 0, y: from), end: CGPoint(x: 0, y: to), options: [.drawsBeforeStartLocation, .drawsAfterEndLocation])
    c.restoreGState()
}

/// Apple's continuous-corner tile, approximated with a superellipse.
func tile(_ r: CGRect) -> CGPath {
    let p = CGMutablePath()
    let n: CGFloat = 5, a = r.width / 2
    for i in 0...360 {
        let t = CGFloat(i) / 360 * 2 * .pi
        let x = r.midX + a * copysign(pow(abs(cos(t)), 2 / n), cos(t)), y = r.midY + a * copysign(pow(abs(sin(t)), 2 / n), sin(t))
        if i == 0 { p.move(to: CGPoint(x: x, y: y)) } else { p.addLine(to: CGPoint(x: x, y: y)) }
    }
    p.closeSubpath()
    return p
}

/// Square shoulders at the top, rounded at the front. y points up here.
func key(_ r: CGRect, _ radius: CGFloat) -> CGPath {
    let p = CGMutablePath()
    p.move(to: CGPoint(x: r.minX, y: r.maxY))
    p.addLine(to: CGPoint(x: r.maxX, y: r.maxY))
    p.addArc(tangent1End: CGPoint(x: r.maxX, y: r.minY), tangent2End: CGPoint(x: r.minX, y: r.minY), radius: radius)
    p.addArc(tangent1End: CGPoint(x: r.minX, y: r.minY), tangent2End: CGPoint(x: r.minX, y: r.maxY), radius: radius)
    p.closeSubpath()
    return p
}

func draw(_ c: CGContext) { // in a 1024-point square, y up
    let body = CGRect(x: 100, y: 100, width: 824, height: 824)
    let shape = tile(body)
    c.saveGState()
    c.setShadow(offset: CGSize(width: 0, height: -10), blur: 24, color: CGColor(gray: 0, alpha: 0.45))
    c.addPath(shape)
    c.setFillColor(gray(0.08))
    c.fillPath()
    c.restoreGState()
    ramp(c, shape, [gray(0.205, 0.014), gray(0.085, 0.008)], [0, 1], from: body.maxY, to: body.minY)

    // Three naturals between two sharps, seen from the player's side.
    let bed = CGRect(x: 212, y: 214, width: 600, height: 500)
    let w = bed.width / 3, gap: CGFloat = 9
    let recess = key(bed.insetBy(dx: -12, dy: -12).offsetBy(dx: 0, dy: 0), 34)
    c.addPath(recess)
    c.setFillColor(gray(0.03, 0.004))
    c.fillPath()
    for i in 0..<3 {
        let r = CGRect(x: bed.minX + CGFloat(i) * w + (i == 0 ? 0 : gap / 2), y: bed.minY, width: w - (i == 1 ? gap : gap / 2), height: bed.height)
        let k = key(r, 24)
        ramp(c, k, [gray(0.60, 0.05), gray(0.80, 0.045), gray(0.915, 0.035)], [0, 0.28, 1], from: r.maxY, to: r.minY + 34)
        c.saveGState()
        c.addPath(k)
        c.clip()
        let lip = CGRect(x: r.minX, y: r.minY, width: r.width, height: 34)
        ramp(c, CGPath(rect: lip, transform: nil), [gray(0.70, 0.05), gray(0.50, 0.045)], [0, 1], from: lip.maxY, to: lip.minY)
        c.setFillColor(CGColor(gray: 1, alpha: 0.75))
        c.fill(CGRect(x: r.minX, y: lip.maxY, width: r.width, height: 4))
        c.restoreGState()
    }
    for (i, lean) in [CGFloat(-10), 10].enumerated() {
        let bw: CGFloat = 122, len: CGFloat = 316
        let r = CGRect(x: bed.minX + CGFloat(i + 1) * w - bw / 2 + lean, y: bed.maxY - len, width: bw, height: len)
        c.saveGState()
        c.setShadow(offset: CGSize(width: 9, height: -13), blur: 20, color: CGColor(gray: 0, alpha: 0.6))
        c.addPath(key(r, 17))
        c.setFillColor(gray(0.05, 0.004))
        c.fillPath()
        c.restoreGState()
        let top = CGRect(x: r.minX + 13, y: r.minY + 34, width: r.width - 26, height: r.height - 34)
        ramp(c, key(top, 13), [gray(0.10, 0.006), gray(0.265, 0.014)], [0, 1], from: top.maxY, to: top.minY)
        c.saveGState()
        c.addPath(key(top, 13))
        c.clip()
        c.setFillColor(CGColor(gray: 1, alpha: 0.28))
        c.fill(CGRect(x: top.minX, y: top.minY, width: top.width, height: 4))
        c.restoreGState()
    }
    // Felt.
    let felt = CGRect(x: bed.minX - 12, y: bed.maxY - 4, width: bed.width + 24, height: 32)
    ramp(c, CGPath(rect: felt, transform: nil),
         [CGColor(srgbRed: 0.76, green: 0.12, blue: 0.13, alpha: 1), CGColor(srgbRed: 0.46, green: 0.04, blue: 0.06, alpha: 1)], [0, 1],
         from: felt.maxY, to: felt.minY)

    c.saveGState()
    c.addPath(shape)
    c.clip()
    c.addPath(shape)
    c.setStrokeColor(CGColor(gray: 1, alpha: 0.13))
    c.setLineWidth(5)
    c.strokePath()
    c.restoreGState()
}

guard CommandLine.arguments.count == 2 else { print("usage: make_icon <out.iconset>"); exit(2) }
let folder = URL(fileURLWithPath: CommandLine.arguments[1])
try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
for (points, scale) in [16, 32, 128, 256, 512].flatMap({ [($0, 1), ($0, 2)] }) {
    let px = points * scale
    let c = CGContext(data: nil, width: px, height: px, bitsPerComponent: 8, bytesPerRow: 0,
                      space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    c.interpolationQuality = .high
    c.scaleBy(x: CGFloat(px) / 1024, y: CGFloat(px) / 1024)
    draw(c)
    let png = NSBitmapImageRep(cgImage: c.makeImage()!).representation(using: .png, properties: [:])!
    try png.write(to: folder.appendingPathComponent("icon_\(points)x\(points)\(scale == 2 ? "@2x" : "").png"))
}