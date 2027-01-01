// Theme.swift: obsidian and brass. One warm neutral hue, one accent, four type sizes.
import AppKit

/// Color tokens, written in OKLCH so they read the same as the listening room's stylesheet.
enum Ink {
    static let sunk = oklch(0.137, 0.006, 70)
    static let bg = oklch(0.165, 0.006, 70)
    static let raise = oklch(0.197, 0.007, 70)
    static let over = oklch(0.232, 0.008, 70)
    static let sel = oklch(0.268, 0.010, 72)
    static let line = oklch(0.93, 0.02, 80, 0.085)
    static let line2 = oklch(0.93, 0.02, 80, 0.17)
    static let glint = oklch(0.97, 0.02, 85, 0.07)
    static let text = oklch(0.915, 0.010, 80)
    static let quiet = oklch(0.785, 0.012, 78)
    static let faint = oklch(0.645, 0.014, 75)
    static let brass = oklch(0.80, 0.098, 78)
    static let bone = oklch(0.83, 0.022, 85)
    static let clay = oklch(0.74, 0.105, 40)
    static let felt = oklch(0.40, 0.125, 24)

    static func oklch(_ l: Double, _ c: Double, _ h: Double, _ alpha: Double = 1) -> NSColor {
        let a = c * cos(h * .pi / 180), b = c * sin(h * .pi / 180)
        let l3 = pow(l + 0.3963377774 * a + 0.2158037573 * b, 3)
        let m3 = pow(l - 0.1055613458 * a - 0.0638541728 * b, 3)
        let s3 = pow(l - 0.0894841775 * a - 1.2914855480 * b, 3)
        func encode(_ x: Double) -> CGFloat {
            let v = min(max(x, 0), 1)
            return CGFloat(v <= 0.0031308 ? 12.92 * v : 1.055 * pow(v, 1 / 2.4) - 0.055)
        }
        return NSColor(
            srgbRed: encode(4.0767416621 * l3 - 3.3077115913 * m3 + 0.2309699292 * s3),
            green: encode(-1.2684380046 * l3 + 2.6097574011 * m3 - 0.3413193965 * s3),
            blue: encode(-0.0041960863 * l3 - 0.7034186147 * m3 + 1.7076147010 * s3),
            alpha: CGFloat(alpha))
    }
}

enum Face {
    static let cap = NSFont.systemFont(ofSize: 10, weight: .medium)
    static let tinyCap = NSFont.systemFont(ofSize: 9, weight: .medium) // only when all 88 keys share a narrow window
    static let small = NSFont.systemFont(ofSize: 11)
    static let body = NSFont.systemFont(ofSize: 12)
    static let name = NSFont.systemFont(ofSize: 13, weight: .medium)
    static let digits = NSFont.monospacedDigitSystemFont(ofSize: 11, weight: .regular)
    static let value = NSFont.monospacedDigitSystemFont(ofSize: 12, weight: .regular)
}

enum Side { case left, center, right }

func textWidth(_ s: String, _ font: NSFont) -> CGFloat {
    ceil((s as NSString).size(withAttributes: [.font: font]).width)
}

/// Draws one line whose capitals are centered on `midY`, shortened with an ellipsis past `max`.
@discardableResult
func drawText(_ s: String, _ font: NSFont, _ color: NSColor, x: CGFloat, midY: CGFloat,
              align: Side = .left, max: CGFloat = .greatestFiniteMagnitude) -> CGFloat {
    guard let ctx = NSGraphicsContext.current?.cgContext, !s.isEmpty else { return 0 }
    let fromContext = NSAttributedString.Key(kCTForegroundColorFromContextAttributeName as String)
    func line(_ t: String) -> CTLine {
        CTLineCreateWithAttributedString(NSAttributedString(string: t, attributes: [.font: font, fromContext: true]))
    }
    var ct = line(s)
    var width = CGFloat(CTLineGetTypographicBounds(ct, nil, nil, nil))
    if width > max, let cut = CTLineCreateTruncatedLine(ct, Double(max), .end, line("…")) {
        ct = cut
        width = CGFloat(CTLineGetTypographicBounds(cut, nil, nil, nil))
    }
    let left = align == .left ? x : (align == .right ? x - width : x - width / 2)
    ctx.saveGState()
    ctx.setFillColor(color.cgColor)
    ctx.textMatrix = CGAffineTransform(scaleX: 1, y: -1)
    ctx.textPosition = CGPoint(x: left, y: (midY + font.capHeight / 2).rounded())
    CTLineDraw(ct, ctx)
    ctx.restoreGState()
    return width
}

extension CGContext {
    /// Fills the current clip (or `path`) with a vertical gradient between `top` and `bottom`.
    func ramp(_ path: CGPath?, _ stops: [(CGFloat, NSColor)], top: CGFloat, bottom: CGFloat) {
        guard let g = CGGradient(colorsSpace: CGColorSpace(name: CGColorSpace.sRGB),
                                 colors: stops.map { $0.1.cgColor } as CFArray,
                                 locations: stops.map { $0.0 }) else { return }
        saveGState()
        if let path { addPath(path); clip() }
        drawLinearGradient(g, start: CGPoint(x: 0, y: top), end: CGPoint(x: 0, y: bottom),
                           options: [.drawsBeforeStartLocation, .drawsAfterEndLocation])
        restoreGState()
    }

    func fill(_ path: CGPath, _ color: NSColor) {
        setFillColor(color.cgColor)
        addPath(path)
        fillPath()
    }

    func stroke(_ path: CGPath, _ color: NSColor, _ width: CGFloat) {
        setStrokeColor(color.cgColor)
        setLineWidth(width)
        addPath(path)
        strokePath()
    }

    func rule(x: CGFloat, y: CGFloat, width: CGFloat, _ color: NSColor = Ink.line) {
        setFillColor(color.cgColor)
        fill(CGRect(x: x, y: y, width: width, height: 1))
    }
}

func round(_ r: CGRect, _ radius: CGFloat) -> CGPath {
    let c = min(radius, r.width / 2, r.height / 2)
    return CGPath(roundedRect: r, cornerWidth: max(c, 0), cornerHeight: max(c, 0), transform: nil)
}

/// A rectangle with square shoulders and rounded lower corners: the shape of every key.
func keyShape(_ r: CGRect, _ radius: CGFloat) -> CGPath {
    let c = min(radius, r.width / 2, r.height / 2)
    let p = CGMutablePath()
    p.move(to: CGPoint(x: r.minX, y: r.minY))
    p.addLine(to: CGPoint(x: r.maxX, y: r.minY))
    p.addArc(tangent1End: CGPoint(x: r.maxX, y: r.maxY), tangent2End: CGPoint(x: r.minX, y: r.maxY), radius: c)
    p.addArc(tangent1End: CGPoint(x: r.minX, y: r.maxY), tangent2End: CGPoint(x: r.minX, y: r.minY), radius: c)
    p.closeSubpath()
    return p
}