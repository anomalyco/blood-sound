// Keys.swift: the keyboard, its 88-key overview, and the three pedals.
import AppKit

/// White-key geometry shared by the big keyboard and the overview strip.
enum Keybed {
    static let whites = keyRange.filter { !isBlack($0) }
    static let blacks = keyRange.filter(isBlack)
    /// Index of the white key at or just below each note.
    static let whiteIndex: [Int: Int] = {
        var map: [Int: Int] = [:]
        for (i, n) in whites.enumerated() {
            map[n] = i
            if isBlack(n + 1) { map[n + 1] = i }
        }
        return map
    }()
    /// Black keys lean away from the middle of their group, as on a real keyboard.
    static func lean(_ n: Int) -> CGFloat { [1: -0.09, 3: 0.09, 6: -0.13, 8: 0, 10: 0.13][n % 12] ?? 0 }
}

final class KeyboardView: Panel {
    private let piano: Piano
    /// First visible white key and how many are visible; fractional while dragging.
    var first: CGFloat = 9 { didSet { if first != oldValue { refit() } } }
    var fitAll = false { didSet { if fitAll != oldValue { refit() } } }
    var onScroll: () -> Void = {}
    /// The note under the A key while typing is on.
    var capBase: Int? { didSet { if capBase != oldValue { needsDisplay = true } } }
    private var drawn = [Piano.Key](repeating: Piano.Key(), count: 128)
    private var mouseNote: Int?
    private var mouseSpot = CGPoint.zero

    init(_ piano: Piano) {
        self.piano = piano
        super.init(frame: .zero)
        clipsToBounds = true
        describe(.group, "Piano keyboard, A0 to C8")
    }

    required init?(coder: NSCoder) { nil }

    // MARK: Geometry

    private static let feltHeight: CGFloat = 4
    private var keyHeight: CGFloat { bounds.height - Self.feltHeight }
    private var blackHeight: CGFloat { (keyHeight * 0.635).rounded() }
    private var lip: CGFloat { min(max(keyHeight * 0.05, 5), 10) }

    var visible: Int {
        guard !fitAll, bounds.width > 0 else { return Keybed.whites.count }
        let ideal = min(max(keyHeight / 5.6, 23), 40)
        return min(max(Int((bounds.width / ideal).rounded()), 14), Keybed.whites.count)
    }

    private var whiteWidth: CGFloat { bounds.width / CGFloat(visible) }
    /// `first`, kept in range: a window that grew can show more keys than are left to its right.
    var origin: CGFloat { fitAll ? 0 : min(max(first, 0), CGFloat(Keybed.whites.count - visible)) }

    func scroll(to index: CGFloat) {
        first = min(max(index, 0), CGFloat(Keybed.whites.count - visible))
    }

    func reveal(_ notes: ClosedRange<Int>) {
        guard !fitAll, let a = Keybed.whiteIndex[max(notes.lowerBound, 21)], let b = Keybed.whiteIndex[min(notes.upperBound, 108)] else { return }
        if CGFloat(a) < origin { scroll(to: CGFloat(a)) }
        if CGFloat(b + 1) > origin + CGFloat(visible) { scroll(to: CGFloat(b + 1 - visible)) }
    }

    private func refit() { needsDisplay = true; onScroll() }

    override func setFrameSize(_ s: NSSize) {
        super.setFrameSize(s)
        needsDisplay = true
    }

    private func edge(_ i: CGFloat) -> CGFloat {
        let scale = window?.backingScaleFactor ?? 2
        return ((i - origin) * whiteWidth * scale).rounded() / scale
    }

    private func slot(_ n: Int) -> CGRect {
        let i = CGFloat(Keybed.whiteIndex[n] ?? 0)
        let top = Self.feltHeight
        if !isBlack(n) { return CGRect(x: edge(i), y: top, width: edge(i + 1) - edge(i), height: keyHeight) }
        let w = (whiteWidth * 0.58).rounded()
        let x = (edge(i + 1) + Keybed.lean(n) * whiteWidth - w / 2).rounded()
        return CGRect(x: x, y: top, width: w, height: blackHeight)
    }

    private func note(at p: CGPoint) -> Int? {
        guard bounds.contains(p) else { return nil }
        let i = Int((p.x / whiteWidth + origin).rounded(.down))
        guard Keybed.whites.indices.contains(i) else { return nil }
        let white = Keybed.whites[i]
        for n in [white - 1, white + 1] where keyRange.contains(n) && isBlack(n) && slot(n).contains(p) { return n }
        return white
    }

    /// Far from you is soft, near you is loud, as if the key were a longer lever.
    private func velocity(at p: CGPoint, on n: Int) -> Float {
        let t = min(max((p.y - Self.feltHeight) / (isBlack(n) ? blackHeight : keyHeight), 0), 1)
        return 0.16 + 0.82 * Float(pow(t, 1.15))
    }

    // MARK: Lights

    func refresh() {
        for n in keyRange {
            let k = piano.keys[n], d = drawn[n]
            if abs(k.light - d.light) > 0.006 || abs(k.dip - d.dip) > 0.02 || k.down != d.down || (k.light == 0) != (d.light == 0) {
                drawn[n] = k
                setNeedsDisplay(slot(n).insetBy(dx: isBlack(n) ? -4 : 0, dy: isBlack(n) ? -5 : 0))
            }
        }
    }

    override func draw(_ dirty: NSRect) {
        let c = ctx
        c.setFillColor(NSColor.black.cgColor)
        c.fill(CGRect(x: 0, y: 0, width: bounds.width, height: bounds.height))
        for n in Keybed.whites where slot(n).intersects(dirty) { drawWhite(n, c) }

        // The fallboard's shadow, then the strip of felt the keys disappear under.
        c.ramp(CGPath(rect: CGRect(x: 0, y: Self.feltHeight, width: bounds.width, height: 22), transform: nil),
               [(0, NSColor.black.withAlphaComponent(0.55)), (0.35, NSColor.black.withAlphaComponent(0.20)), (1, NSColor.black.withAlphaComponent(0))],
               top: Self.feltHeight, bottom: Self.feltHeight + 22)
        for n in Keybed.blacks where slot(n).insetBy(dx: -5, dy: -6).intersects(dirty) { drawBlack(n, c) }
        c.ramp(CGPath(rect: CGRect(x: 0, y: 0, width: bounds.width, height: Self.feltHeight), transform: nil),
               [(0, Ink.oklch(0.30, 0.10, 24)), (1, Ink.felt)], top: 0, bottom: Self.feltHeight)
    }

    private func drawWhite(_ n: Int, _ c: CGContext) {
        let k = drawn[n]
        let r = slot(n)
        let key = CGRect(x: r.minX, y: r.minY, width: r.width - 1, height: r.height)
        let dip = CGFloat(k.dip), light = CGFloat(k.light)
        let shape = keyShape(key, min(4, key.width * 0.17))
        let lipTop = key.maxY - lip + dip * (lip * 0.55)
        c.ramp(shape, [(0, Ink.oklch(0.785, 0.020, 84)), (0.45, Ink.oklch(0.850, 0.020, 86)), (1, Ink.oklch(0.895, 0.018, 88))],
               top: key.minY, bottom: lipTop)
        c.saveGState()
        c.addPath(shape)
        c.clip()

        if dip > 0 { // the neighbors, still up, shade a key that is down
            let shade = NSColor.black.withAlphaComponent(0.20 * dip)
            c.ramp(nil, [(0, shade), (0.6, NSColor.black.withAlphaComponent(0.05 * dip)), (1, NSColor.black.withAlphaComponent(0))],
                   top: key.minY, bottom: lipTop)
            for x in [key.minX, key.maxX - 2.5] {
                c.setFillColor(NSColor.black.withAlphaComponent(0.16 * dip).cgColor)
                c.fill(CGRect(x: x, y: key.minY, width: 2.5, height: lipTop - key.minY))
            }
        }
        if light > 0 {
            let strength = k.down ? 0.92 : 0.70
            c.ramp(CGPath(rect: CGRect(x: key.minX, y: key.minY, width: key.width, height: lipTop - key.minY), transform: nil),
                   [(0, Ink.oklch(0.74, 0.115, 72, 0.10 * light)), (0.5, Ink.oklch(0.77, 0.118, 74, 0.45 * light * strength)), (1, Ink.oklch(0.80, 0.125, 77, light * strength))],
                   top: key.minY, bottom: lipTop)
        }
        // The front edge of the key, catching the light where the top turns down.
        c.ramp(CGPath(rect: CGRect(x: key.minX, y: lipTop, width: key.width, height: key.maxY - lipTop), transform: nil),
               [(0, Ink.oklch(0.70, 0.022, 82)), (1, Ink.oklch(0.52, 0.020, 80))], top: lipTop, bottom: key.maxY)
        c.setFillColor(NSColor.white.withAlphaComponent(0.55 - 0.3 * dip).cgColor)
        c.fill(CGRect(x: key.minX, y: lipTop - 0.75, width: key.width, height: 0.75))
        c.setFillColor(NSColor.white.withAlphaComponent(0.30).cgColor)
        c.fill(CGRect(x: key.minX, y: key.minY, width: 0.75, height: lipTop - key.minY))
        c.setFillColor(NSColor.black.withAlphaComponent(0.14).cgColor)
        c.fill(CGRect(x: key.maxX - 0.75, y: key.minY, width: 0.75, height: key.height))
        c.restoreGState()

        var y = lipTop - 10
        if n % 12 == 0 {
            drawText(octaveName(n), whiteWidth < 17 ? Face.tinyCap : Face.cap, Ink.oklch(0.44, 0.02, 72), x: key.midX, midY: y, align: .center)
        }
        if let cap = typeCap(n) {
            y -= 16
            drawText(cap, Face.cap, Ink.oklch(0.56, 0.02, 74), x: key.midX, midY: y, align: .center)
        }
    }

    private func drawBlack(_ n: Int, _ c: CGContext) {
        let k = drawn[n]
        let r = slot(n)
        let dip = CGFloat(k.dip), light = CGFloat(k.light)
        let cast = 1 - 0.65 * dip
        c.fill(keyShape(CGRect(x: r.minX - 1, y: r.minY, width: r.width + 1 + 3 * cast, height: r.height + 4 * cast), 4), NSColor.black.withAlphaComponent(0.22))
        c.fill(keyShape(CGRect(x: r.minX - 0.5, y: r.minY, width: r.width + 0.5 + 1.5 * cast, height: r.height + 2 * cast), 3.5), NSColor.black.withAlphaComponent(0.34))

        c.ramp(keyShape(r, 3), [(0, Ink.oklch(0.09, 0.004, 70)), (0.90, Ink.oklch(0.20, 0.006, 70)), (1, Ink.oklch(0.12, 0.004, 70))], top: r.minY, bottom: r.maxY)
        let side = max(1.5, r.width * 0.11)
        let slope = max(5, r.height * 0.085) * (1 - 0.45 * dip)
        let top = CGRect(x: r.minX + side, y: r.minY, width: r.width - 2 * side, height: r.height - slope)
        let face = keyShape(top, 2.5)
        c.ramp(face, [(0, Ink.oklch(0.175, 0.005, 70)), (0.55, Ink.oklch(0.235, 0.006, 70)), (1, Ink.oklch(0.325, 0.009, 72))], top: top.minY, bottom: top.maxY)
        if light > 0 {
            let strength = k.down ? 0.95 : 0.65
            c.ramp(face, [(0, Ink.oklch(0.55, 0.10, 70, 0.05 * light)), (0.45, Ink.oklch(0.62, 0.11, 72, 0.36 * light * strength)), (1, Ink.oklch(0.76, 0.125, 76, light * strength))],
                   top: top.minY, bottom: top.maxY)
        }
        c.saveGState()
        c.addPath(face)
        c.clip()
        c.setFillColor(NSColor.white.withAlphaComponent(0.13).cgColor)
        c.fill(CGRect(x: top.minX, y: top.minY, width: 0.75, height: top.height))
        c.setFillColor(NSColor.white.withAlphaComponent(0.26 - 0.1 * dip).cgColor)
        c.fill(CGRect(x: top.minX, y: top.maxY - 0.75, width: top.width, height: 0.75))
        c.restoreGState()
        if let cap = typeCap(n) {
            drawText(cap, Face.cap, light > 0.3 ? Ink.sunk : Ink.oklch(0.70, 0.015, 76), x: r.midX, midY: top.maxY - 12, align: .center)
        }
    }

    private func typeCap(_ n: Int) -> String? {
        guard let base = capBase, whiteWidth >= 13, Piano.typeCaps.indices.contains(n - base) else { return nil }
        return Piano.typeCaps[n - base]
    }

    // MARK: Mouse

    override func mouseDown(with event: NSEvent) {
        let p = convert(event.locationInWindow, from: nil)
        mouseSpot = p
        strike(p)
    }

    override func mouseDragged(with event: NSEvent) {
        let p = convert(event.locationInWindow, from: nil)
        let held = CGPoint(x: min(max(p.x, 0), bounds.width - 1), y: min(max(p.y, Self.feltHeight), bounds.height - 1))
        let from = mouseSpot
        mouseSpot = held
        // A fast sweep skips keys between mouse events; brush each one it crossed.
        let steps = Int(abs(held.x - from.x) / (whiteWidth * 0.4))
        if steps > 1 {
            var last = mouseNote
            for s in 1..<steps {
                let t = CGFloat(s) / CGFloat(steps)
                let q = CGPoint(x: from.x + (held.x - from.x) * t, y: from.y + (held.y - from.y) * t)
                if let n = note(at: q), n != last, n != note(at: held) { piano.tap(n, velocity(at: q, on: n), for: 0.09); last = n }
            }
        }
        if note(at: held) != mouseNote { strike(held) }
    }

    override func mouseUp(with event: NSEvent) { lift() }

    private func strike(_ p: CGPoint) {
        lift()
        guard let n = note(at: p) else { return }
        mouseNote = n
        piano.press(n, velocity(at: p, on: n))
    }

    /// Also called from the tick when the button is up, in case the system swallowed the mouse-up.
    func lift() {
        if let n = mouseNote { piano.release(n) }
        mouseNote = nil
    }

    override func scrollWheel(with event: NSEvent) {
        guard !fitAll else { return }
        let d = abs(event.scrollingDeltaX) > abs(event.scrollingDeltaY) ? event.scrollingDeltaX : event.scrollingDeltaY
        scroll(to: origin - d / (event.hasPreciseScrollingDeltas ? whiteWidth : 1))
    }
}

/// All 88 keys at a glance: what is sounding, and which part of the keyboard is on screen.
final class OverviewStrip: Panel {
    private let piano: Piano
    private weak var board: KeyboardView?
    private var drawn = [Piano.Key](repeating: Piano.Key(), count: 128)
    private var grab: CGFloat?

    init(_ piano: Piano, _ board: KeyboardView) {
        self.piano = piano
        self.board = board
        super.init(frame: .zero)
        describe(.scrollBar, "Keyboard range", help: "Drag to move along the 88 keys")
    }

    required init?(coder: NSCoder) { nil }

    private var unit: CGFloat { bounds.width / CGFloat(Keybed.whites.count) }

    var frameRect: CGRect {
        guard let b = board else { return bounds }
        return CGRect(x: b.origin * unit, y: 0, width: CGFloat(b.visible) * unit, height: bounds.height)
    }

    func refresh() {
        for n in keyRange where abs(piano.keys[n].light - drawn[n].light) > 0.03 || (piano.keys[n].light == 0) != (drawn[n].light == 0) {
            drawn[n] = piano.keys[n]
            needsDisplay = true
        }
    }

    override func draw(_ dirty: NSRect) {
        let c = ctx
        let window = frameRect.insetBy(dx: 0.5, dy: 0.5)
        let keys = bounds.insetBy(dx: 0, dy: 3)
        let all = board?.fitAll ?? false
        for (i, n) in Keybed.whites.enumerated() {
            let r = CGRect(x: CGFloat(i) * unit, y: keys.minY, width: unit - 0.75, height: keys.height)
            let inside = all || window.contains(CGPoint(x: r.midX, y: r.midY))
            c.setFillColor(Ink.oklch(inside ? 0.58 : 0.33, 0.012, 82).cgColor)
            c.fill(r)
            lamp(n, CGRect(x: r.midX - 1.75, y: r.maxY - 6, width: 3.5, height: 3.5), c)
        }
        for n in Keybed.blacks {
            let x = CGFloat(Keybed.whiteIndex[n]! + 1) * unit + Keybed.lean(n) * unit
            let r = CGRect(x: x - unit * 0.3, y: keys.minY, width: unit * 0.6, height: keys.height * 0.58)
            c.setFillColor(Ink.sunk.cgColor)
            c.fill(r)
            lamp(n, CGRect(x: r.midX - 1.75, y: r.maxY - 5, width: 3.5, height: 3.5), c)
        }
        if !all { c.stroke(round(window, 3), Ink.brass, 1) }
    }

    private func lamp(_ n: Int, _ r: CGRect, _ c: CGContext) {
        let l = CGFloat(drawn[n].light)
        guard l > 0 else { return }
        c.fill(CGPath(ellipseIn: r, transform: nil), Ink.oklch(0.87, 0.115, 80, min(1, 0.45 + l)))
    }

    private func follow(_ event: NSEvent) {
        guard let b = board, !b.fitAll else { return }
        b.scroll(to: (convert(event.locationInWindow, from: nil).x - (grab ?? 0)) / unit)
    }

    override func mouseDown(with event: NSEvent) {
        let x = convert(event.locationInWindow, from: nil).x
        grab = frameRect.contains(CGPoint(x: x, y: 1)) ? x - frameRect.minX : frameRect.width / 2
        follow(event)
    }

    override func mouseDragged(with event: NSEvent) { follow(event) }

    override func mouseUp(with event: NSEvent) {
        grab = nil
        if let b = board { b.scroll(to: b.origin.rounded()) }
    }

    override func scrollWheel(with event: NSEvent) { board?.scrollWheel(with: event) }
}

/// A brass pedal. Hold it down, slide up while holding for half-pedal, double-click to leave it down.
final class PedalView: Panel {
    static let names = ["Una Corda", "Sostenuto", "Sustain"]
    private static let ccs = [67, 66, 64]
    private let which: Int
    private let piano: Piano
    private var depth: Float = 0
    private var latched = false
    private var holding = false
    private var willLatch = false
    private var startY: CGFloat = 0

    init(_ which: Int, _ piano: Piano) {
        self.which = which
        self.piano = piano
        super.init(frame: .zero)
        let half = which == 1 ? "" : " Slide up while holding for half-pedal."
        describe(.slider, Self.names[which], help: "Hold to press.\(half) Double-click to leave it down. (CC \(Self.ccs[which]))")
        setAccessibilityValue(reading)
    }

    required init?(coder: NSCoder) { nil }

    func refresh() {
        let p = piano.snap.pedal
        let d = [p.0, p.1, p.2][which]
        guard d != depth || latched != piano.latched[which] else { return }
        depth = d
        latched = piano.latched[which]
        setAccessibilityValue(reading)
        needsDisplay = true
    }

    private var reading: String {
        if depth < 0.01 { return "Up" }
        let on = which == 1 ? depth >= 0.5 : depth > 0.99
        return on ? (latched ? "Held" : "Down") : "\(Int((depth * 100).rounded()))%"
    }

    override func draw(_ dirty: NSRect) {
        let c = ctx
        let d = CGFloat(depth)
        let width: CGFloat = 28, top = bounds.midY - 25
        let drop = 5 * d

        // The slot in the lyre, then the pedal: a narrow neck opening into a rounded toe.
        c.fill(round(CGRect(x: width / 2 - 10, y: top - 2, width: 20, height: 8), 3), Ink.oklch(0.09, 0.004, 70))
        let y0 = top + 1, y1 = top + 44 + drop
        let p = CGMutablePath()
        let cx = width / 2
        for side in [CGFloat(1), -1] {
            // Slim where it leaves the slot, then nearly parallel sides down to a full round toe.
            if side > 0 {
                p.move(to: CGPoint(x: cx - 7, y: y0))
                p.addLine(to: CGPoint(x: cx + 7, y: y0))
                p.addCurve(to: CGPoint(x: cx + 13, y: y1 - 10), control1: CGPoint(x: cx + 9, y: y0 + 7), control2: CGPoint(x: cx + 13, y: y0 + 14))
                p.addCurve(to: CGPoint(x: cx, y: y1), control1: CGPoint(x: cx + 13, y: y1 - 2.5), control2: CGPoint(x: cx + 8, y: y1))
            } else {
                p.addCurve(to: CGPoint(x: cx - 13, y: y1 - 10), control1: CGPoint(x: cx - 8, y: y1), control2: CGPoint(x: cx - 13, y: y1 - 2.5))
                p.addCurve(to: CGPoint(x: cx - 7, y: y0), control1: CGPoint(x: cx - 13, y: y0 + 14), control2: CGPoint(x: cx - 9, y: y0 + 7))
            }
        }
        p.closeSubpath()
        c.saveGState()
        c.setShadow(offset: CGSize(width: 0, height: -3.5 * (1 - 0.7 * d)), blur: 6 - 3 * d, color: NSColor.black.withAlphaComponent(0.65).cgColor)
        c.fill(p, Ink.over)
        c.restoreGState()
        let l = 0.09 * Double(d) + (hovering ? 0.02 : 0)
        c.ramp(p, [(0, Ink.oklch(0.30 + l * 0.4, 0.045, 74)), (0.42, Ink.oklch(0.56 + l, 0.075, 77)), (0.80, Ink.oklch(0.72 + l, 0.088, 80)), (1, Ink.oklch(0.50 + l, 0.070, 74))],
               top: y0, bottom: y1)
        c.saveGState()
        c.addPath(p)
        c.clip()
        // Rolled metal: darker toward both edges, one soft streak of light left of center.
        let clear = NSColor.black.withAlphaComponent(0), edge = NSColor.black.withAlphaComponent(0.30)
        if let g = CGGradient(colorsSpace: CGColorSpace(name: CGColorSpace.sRGB),
                              colors: [edge, clear, Ink.oklch(0.96, 0.05, 88, 0.30), clear, edge].map(\.cgColor) as CFArray,
                              locations: [0, 0.24, 0.40, 0.58, 1]) {
            c.drawLinearGradient(g, start: CGPoint(x: cx - 13, y: 0), end: CGPoint(x: cx + 13, y: 0), options: [])
        }
        c.stroke(p, Ink.oklch(0.95, 0.06, 85, 0.36), 1.5)
        c.restoreGState()

        let x = width + 12
        drawText(Self.names[which], Face.body, Ink.quiet, x: x, midY: bounds.midY - 9, max: bounds.width - x)
        drawText(reading, Face.digits, depth > 0 ? Ink.brass : Ink.faint, x: x, midY: bounds.midY + 9, max: bounds.width - x)
    }

    override func mouseDown(with event: NSEvent) {
        willLatch = event.clickCount == 2
        holding = true
        startY = event.locationInWindow.y
        piano.latch(which, false)
        piano.pedal(which, 1)
    }

    override func mouseDragged(with event: NSEvent) {
        guard which != 1 else { return }
        piano.pedal(which, 1 - Float(min(max((event.locationInWindow.y - startY) / 48, 0), 1)))
    }

    override func mouseUp(with event: NSEvent) { letGo() }

    func letGo() {
        guard holding else { return }
        holding = false
        if willLatch { piano.latch(which, true) } else { piano.pedal(which, 0) }
        willLatch = false
    }

    override func accessibilityPerformIncrement() -> Bool { piano.pedal(which, 1); piano.latch(which, true); return true }
    override func accessibilityPerformDecrement() -> Bool { piano.pedal(which, 0); piano.latch(which, false); return true }
}