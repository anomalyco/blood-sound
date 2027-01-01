// Controls.swift: chips, dials, segments, and readouts. Each draws itself and reports one gesture.
import AppKit

class Panel: NSView {
    override var isFlipped: Bool { true }
    override var mouseDownCanMoveWindow: Bool { false }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    private(set) var hovering = false

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.forEach(removeTrackingArea)
        addTrackingArea(NSTrackingArea(rect: .zero, options: [.mouseEnteredAndExited, .activeInActiveApp, .inVisibleRect], owner: self))
    }

    override func mouseEntered(with event: NSEvent) { hovering = true; needsDisplay = true }
    override func mouseExited(with event: NSEvent) { hovering = false; needsDisplay = true }

    var ctx: CGContext { NSGraphicsContext.current!.cgContext }

    func describe(_ role: NSAccessibility.Role, _ label: String, help: String? = nil) {
        setAccessibilityElement(true)
        setAccessibilityRole(role)
        setAccessibilityLabel(label)
        toolTip = help
    }
}

/// A push or toggle button. With `menu` set, pressing opens the menu under the chip instead.
final class Chip: Panel {
    var title: String { didSet { if title != oldValue { needsDisplay = true; setAccessibilityLabel(title) } } }
    var caption = "" { didSet { if caption != oldValue { needsDisplay = true } } }
    var lit = false { didSet { if lit != oldValue { needsDisplay = true } } }
    var marked = false { didSet { if marked != oldValue { needsDisplay = true } } }
    var lamp: Float? { didSet { if lamp != oldValue { needsDisplay = true } } }
    let framed: Bool
    var action: () -> Void = {}
    var menuItems: (() -> [NSMenuItem])?
    private var pressed = false { didSet { needsDisplay = true } }

    init(_ title: String, caption: String = "", framed: Bool = true, help: String? = nil) {
        self.title = title
        self.caption = caption
        self.framed = framed
        super.init(frame: .zero)
        describe(.button, title, help: help)
    }

    required init?(coder: NSCoder) { nil }

    private var inset: CGFloat { 10 }

    /// Width that fits the current text.
    var fitting: CGFloat {
        var w = 2 * inset + textWidth(title, Face.body)
        if !caption.isEmpty { w += textWidth(caption, Face.body) + 7 }
        if lamp != nil { w += 13 }
        if marked { w += 10 }
        if menuItems != nil { w += 14 }
        return w
    }

    override func draw(_ dirty: NSRect) {
        let c = ctx
        let r = bounds.insetBy(dx: 0.5, dy: 0.5)
        let shape = round(r, 6)
        if pressed || lit {
            c.fill(shape, Ink.sunk)
            c.stroke(shape, Ink.line2, 1)
        } else if framed {
            c.fill(shape, hovering ? Ink.over : Ink.raise)
            c.stroke(shape, Ink.line, 1)
            c.rule(x: r.minX + 5, y: 1, width: r.width - 10, Ink.glint)
        } else if hovering {
            c.fill(shape, Ink.raise)
        }
        let mid = bounds.midY
        var x = inset
        var right = bounds.maxX - inset
        if menuItems != nil {
            let p = CGMutablePath()
            p.move(to: CGPoint(x: right - 7, y: mid - 1.75))
            p.addLine(to: CGPoint(x: right - 3.5, y: mid + 1.75))
            p.addLine(to: CGPoint(x: right, y: mid - 1.75))
            c.setLineCap(.round)
            c.setLineJoin(.round)
            c.stroke(p, Ink.faint, 1.25)
            right -= 14
        }
        if let lamp {
            let dot = CGRect(x: x, y: mid - 2.5, width: 5, height: 5)
            c.fill(CGPath(ellipseIn: dot, transform: nil), Ink.sel)
            c.fill(CGPath(ellipseIn: dot, transform: nil), Ink.brass.withAlphaComponent(CGFloat(lamp)))
            x += 13
        }
        if !caption.isEmpty { x += drawText(caption, Face.body, Ink.faint, x: x, midY: mid) + 7 }
        let ink = lit ? Ink.brass : (framed || hovering ? Ink.text : Ink.quiet)
        x += drawText(title, Face.body, ink, x: x, midY: mid, max: right - x - (marked ? 10 : 0))
        if marked { c.fill(CGPath(ellipseIn: CGRect(x: x + 6, y: mid - 2, width: 4, height: 4), transform: nil), Ink.brass) }
    }

    override func mouseDown(with event: NSEvent) {
        pressed = true
        if menuItems != nil {
            openMenu()
            pressed = false
        }
    }

    override func mouseDragged(with event: NSEvent) {
        if menuItems == nil { pressed = bounds.contains(convert(event.locationInWindow, from: nil)) }
    }

    override func mouseUp(with event: NSEvent) {
        guard pressed else { return }
        pressed = false
        action()
    }

    private func openMenu() {
        guard let items = menuItems?() else { return }
        let menu = NSMenu()
        menu.autoenablesItems = false
        items.forEach(menu.addItem)
        menu.minimumWidth = bounds.width
        menu.popUp(positioning: nil, at: NSPoint(x: 0, y: bounds.maxY + 5), in: self)
    }

    override func accessibilityPerformPress() -> Bool {
        if menuItems != nil { openMenu() } else { action() }
        return true
    }
}

/// A menu item that runs a closure.
final class Pick: NSMenuItem {
    private let run: () -> Void

    init(_ title: String, on: Bool = false, key: String = "", _ run: @escaping () -> Void) {
        self.run = run
        super.init(title: title, action: #selector(fire), keyEquivalent: key)
        target = self
        state = on ? .on : .off
    }

    required init(coder: NSCoder) { fatalError("Menus are built in code.") }

    @objc private func fire() { run() }

    static func note(_ title: String) -> NSMenuItem {
        let i = NSMenuItem(title: title, action: nil, keyEquivalent: "")
        i.isEnabled = false
        return i
    }
}

/// The one audio switch: a lamp, the state, and what the hardware is really doing.
final class AudioPill: Panel {
    var state = Piano.Audio.ready
    var reading = ""
    var compact = false
    var action: () -> Void = {}
    private var shown = ""

    init() {
        super.init(frame: .zero)
        describe(.checkBox, "Audio")
    }

    required init?(coder: NSCoder) { nil }

    private var words: (title: String, detail: String, tone: NSColor) {
        switch state {
        case .ready: return ("Audio Off", "Ready", Ink.quiet)
        case .starting: return ("Audio On", "Starting…", Ink.quiet)
        case .on: return ("Audio On", reading, Ink.text)
        case .off: return ("Audio Off", "", Ink.quiet)
        case .failed: return ("Audio Off", "Can’t start", Ink.clay)
        case .silent: return ("Audio Off", "Silent mode", Ink.quiet)
        }
    }

    func sync(_ s: Piano.Audio, _ r: String, help: String) {
        let key = "\(s)|\(r)"
        toolTip = help
        guard key != shown else { return }
        shown = key
        state = s
        reading = r
        setAccessibilityValue(s == .on ? 1 : 0)
        needsDisplay = true
    }

    override func draw(_ dirty: NSRect) {
        let c = ctx
        let on = state == .on || state == .starting
        let r = bounds.insetBy(dx: 0.5, dy: 0.5)
        let shape = round(r, r.height / 2)
        c.fill(shape, on ? Ink.sunk : (hovering ? Ink.over : Ink.raise))
        c.stroke(shape, on ? Ink.line2 : Ink.line, 1)
        let mid = bounds.midY
        let lamp = CGPath(ellipseIn: CGRect(x: 11, y: mid - 3.5, width: 7, height: 7), transform: nil)
        if state == .on {
            c.saveGState()
            c.setShadow(offset: .zero, blur: 6, color: Ink.brass.withAlphaComponent(0.7).cgColor)
            c.fill(lamp, Ink.brass)
            c.restoreGState()
        } else {
            c.fill(lamp, state == .starting ? Ink.brass.withAlphaComponent(0.45) : Ink.sel)
        }
        let w = words
        var x: CGFloat = 26
        if !compact || w.detail.isEmpty { x += drawText(w.title, Face.body, on ? Ink.brass : Ink.text, x: x, midY: mid) + 10 }
        drawText(w.detail, Face.digits, w.tone, x: x, midY: mid, max: bounds.maxX - 12 - x)
    }

    override func mouseUp(with event: NSEvent) {
        if bounds.contains(convert(event.locationInWindow, from: nil)) { action() }
    }

    override func mouseDown(with event: NSEvent) {}
    override func accessibilityPerformPress() -> Bool { action(); return true }
}

/// One of the seven pianos. The lit cell carries a brass rule on the divider below it.
final class InstrumentCell: Panel {
    let index: Int
    var chosen = false { didSet { if chosen != oldValue { needsDisplay = true; setAccessibilityValue(chosen ? 1 : 0) } } }
    var action: () -> Void = {}

    init(_ index: Int) {
        self.index = index
        super.init(frame: .zero)
        describe(.radioButton, instruments[index].name, help: "\(instruments[index].line) (⌘\(index + 1))")
    }

    required init?(coder: NSCoder) { nil }

    override func draw(_ dirty: NSRect) {
        let i = instruments[index]
        drawText(i.name, Face.name, chosen ? Ink.brass : (hovering ? Ink.text : Ink.quiet), x: 0, midY: 20, max: bounds.width - 10)
        drawText(i.line, Face.small, chosen ? Ink.quiet : Ink.faint, x: 0, midY: 37, max: bounds.width - 10)
        if chosen { ctx.rule(x: 0, y: bounds.maxY - 1, width: bounds.width - 16, Ink.brass) }
    }

    override func mouseDown(with event: NSEvent) { action() }
    override func accessibilityPerformPress() -> Bool { action(); return true }
}

/// A rotary control. The whole cell is the handle: drag up or down, Shift for fine, double-click for home.
final class Dial: Panel {
    enum Style { case hero, small, bare }

    let spec: KnobSpec
    let style: Style
    var diameter: CGFloat = 60 { didSet { if diameter != oldValue { needsDisplay = true } } }
    /// Smaller type and gaps for the narrowest windows.
    var tight = false { didSet { if tight != oldValue { needsDisplay = true } } }
    var value: Float { didSet { if value != oldValue { needsDisplay = true; setAccessibilityValue(spec.show(value)) } } }
    var home: Float { didSet { if home != oldValue { needsDisplay = true } } }
    /// Why this knob does nothing right now, shown in place of its value.
    var inert: String? { didSet { if inert != oldValue { needsDisplay = true } } }
    var action: (Float) -> Void = { _ in }
    private var travel: Float = 0
    private var dragging = false

    init(_ spec: KnobSpec, _ style: Style, value: Float) {
        self.spec = spec
        self.style = style
        self.value = value
        home = value
        super.init(frame: .zero)
        describe(.slider, spec.name, help: "\(spec.hint). Drag to turn, hold Shift for fine steps, double-click to reset.")
        setAccessibilityValue(spec.show(value))
    }

    required init?(coder: NSCoder) { nil }

    private static let start = CGFloat.pi * 0.75, sweep = CGFloat.pi * 1.5

    override func draw(_ dirty: NSRect) {
        let c = ctx
        let live = inert == nil
        let radius = diameter / 2
        let o = CGPoint(x: radius, y: bounds.midY)
        let f = CGFloat(spec.fraction(value))
        let angle = Self.start + Self.sweep * f
        let homeAngle = Self.start + Self.sweep * CGFloat(spec.fraction(home))
        let line: CGFloat = style == .hero ? 2.5 : 2
        func at(_ a: CGFloat, _ r: CGFloat) -> CGPoint { CGPoint(x: o.x + cos(a) * r, y: o.y + sin(a) * r) }
        func arc(_ from: CGFloat, _ to: CGFloat, _ r: CGFloat) -> CGPath {
            let p = CGMutablePath()
            p.addArc(center: o, radius: r, startAngle: from, endAngle: to, clockwise: false)
            return p
        }

        // Travel, value, and the preset's own setting.
        let track = radius - line / 2
        c.setLineCap(.butt)
        c.stroke(arc(Self.start, Self.start + Self.sweep, track), Ink.sel, line)
        if live {
            var from = Self.start
            if case .around(let mid) = spec.taper { from += Self.sweep * CGFloat(spec.fraction(mid)) }
            if abs(angle - from) > 0.001 { c.stroke(arc(min(from, angle), max(from, angle), track), Ink.brass, line) }
            if abs(homeAngle - angle) > 0.03 {
                let tick = CGMutablePath()
                tick.move(to: at(homeAngle, radius - line - 2.5))
                tick.addLine(to: at(homeAngle, radius))
                c.stroke(tick, Ink.text, 1.25)
            }
        }

        // Cap: a dark turned disc, lit from above.
        let body = radius - line - (style == .hero ? 5 : 3)
        let disc = CGRect(x: o.x - body, y: o.y - body, width: 2 * body, height: 2 * body)
        let cap = CGPath(ellipseIn: disc, transform: nil)
        c.saveGState()
        c.setShadow(offset: CGSize(width: 0, height: style == .hero ? -3 : -1.5), blur: style == .hero ? 7 : 3,
                    color: NSColor.black.withAlphaComponent(0.6).cgColor)
        c.fill(cap, Ink.over)
        c.restoreGState()
        let lift = hovering || dragging ? 0.03 : 0.0
        c.ramp(cap, [(0, Ink.oklch(0.36 + lift, 0.010, 72)), (1, Ink.oklch(0.185 + lift, 0.007, 70))], top: disc.minY, bottom: disc.maxY)
        if style == .hero {
            c.setLineWidth(0.75)
            c.setStrokeColor(NSColor.black.withAlphaComponent(0.34).cgColor)
            for i in 0..<60 {
                let a = CGFloat(i) / 60 * 2 * .pi
                c.move(to: at(a, body - 3.5))
                c.addLine(to: at(a, body - 0.5))
            }
            c.strokePath()
        }
        let face = disc.insetBy(dx: style == .hero ? 4.5 : 2, dy: style == .hero ? 4.5 : 2)
        c.ramp(CGPath(ellipseIn: face, transform: nil),
               [(0, Ink.oklch(0.215 + lift, 0.008, 70)), (1, Ink.oklch(0.275 + lift, 0.009, 72))], top: face.minY, bottom: face.maxY)
        c.stroke(CGPath(ellipseIn: disc.insetBy(dx: 0.5, dy: 0.5), transform: nil), Ink.line2, 0.75)

        let hand = CGMutablePath()
        hand.move(to: at(angle, body * 0.42))
        hand.addLine(to: at(angle, body * (style == .hero ? 0.80 : 0.86)))
        c.setLineCap(.round)
        c.stroke(hand, live ? Ink.brass : Ink.faint.withAlphaComponent(0.5), style == .hero ? 2.5 : 2)

        // Name over value, both on the text spine to the right of the cap.
        let x = diameter + (style == .hero ? (tight ? 9 : 13) : (tight ? 7 : 9))
        let room = bounds.width - x
        let reading = inert ?? spec.show(value)
        if style == .bare {
            drawText(reading, Face.digits, Ink.text, x: x, midY: o.y, max: room)
        } else {
            let gap: CGFloat = style == .hero ? 9 : 7.5
            let font = style == .hero && !tight ? Face.body : Face.small
            let name = textWidth(spec.name, font) > room ? spec.brief ?? spec.name : spec.name
            drawText(name, font, live ? Ink.quiet : Ink.faint, x: x, midY: o.y - gap, max: room)
            drawText(reading, style == .hero ? Face.value : Face.digits, live ? Ink.text : Ink.faint, x: x, midY: o.y + gap, max: room)
        }
    }

    private func move(_ by: Float) {
        guard inert == nil else { return }
        travel = min(max(travel + by, 0), 1)
        action(spec.value(travel))
    }

    override func mouseDown(with event: NSEvent) {
        guard inert == nil else { return }
        if event.clickCount == 2 { action(home) }
        travel = spec.fraction(value)
        dragging = true
        needsDisplay = true
    }

    override func mouseDragged(with event: NSEvent) {
        guard dragging else { return }
        move(-Float(event.deltaY) / (event.modifierFlags.contains(.shift) ? 1800 : 190))
    }

    override func mouseUp(with event: NSEvent) { dragging = false; needsDisplay = true }

    override func scrollWheel(with event: NSEvent) {
        guard inert == nil, event.momentumPhase.isEmpty, event.scrollingDeltaY != 0 else { return }
        travel = spec.fraction(value)
        move(Float(event.scrollingDeltaY) / (event.hasPreciseScrollingDeltas ? 420 : 40))
    }

    override func accessibilityPerformIncrement() -> Bool { travel = spec.fraction(value); move(0.05); return true }
    override func accessibilityPerformDecrement() -> Bool { travel = spec.fraction(value); move(-0.05); return true }
}

/// Soft, Normal, Hard, with the curve each one puts between your hand and the hammer.
final class TouchPicker: Panel {
    var chosen = 1 { didSet { if chosen != oldValue { needsDisplay = true; setAccessibilityValue(touches[chosen].name) } } }
    var action: (Int) -> Void = { _ in }
    private let curve: CGFloat = 30, segment: CGFloat = 52

    init() {
        super.init(frame: .zero)
        describe(.radioGroup, "Velocity curve", help: "Velocity curve: how hard you have to play for a loud note")
        setAccessibilityValue(touches[chosen].name)
    }

    required init?(coder: NSCoder) { nil }

    var fitting: CGFloat { curve + 8 + segment * 3 + 4 }

    override func draw(_ dirty: NSRect) {
        let c = ctx
        let plot = CGRect(x: 0, y: bounds.midY - 10, width: curve, height: 20)
        let diagonal = CGMutablePath(), line = CGMutablePath()
        diagonal.move(to: CGPoint(x: plot.minX, y: plot.maxY))
        diagonal.addLine(to: CGPoint(x: plot.maxX, y: plot.minY))
        for i in 0...24 {
            let t = CGFloat(i) / 24
            let p = CGPoint(x: plot.minX + t * plot.width, y: plot.maxY - pow(t, CGFloat(touches[chosen].gamma)) * plot.height)
            if i == 0 { line.move(to: p) } else { line.addLine(to: p) }
        }
        c.stroke(diagonal, Ink.line2, 1)
        c.setLineCap(.round)
        c.stroke(line, Ink.brass, 1.5)

        let well = CGRect(x: curve + 8.5, y: 0.5, width: segment * 3 + 3, height: bounds.height - 1)
        c.fill(round(well, 6), Ink.sunk)
        c.stroke(round(well, 6), Ink.line, 1)
        for (i, t) in touches.enumerated() {
            let cell = CGRect(x: well.minX + 1.5 + CGFloat(i) * segment, y: 2, width: segment, height: bounds.height - 4)
            if i == chosen { c.fill(round(cell, 4.5), Ink.sel) }
            drawText(t.name, Face.body, i == chosen ? Ink.text : Ink.quiet, x: cell.midX, midY: bounds.midY, align: .center)
        }
    }

    override func mouseDown(with event: NSEvent) {
        let x = convert(event.locationInWindow, from: nil).x - curve - 10
        if x >= 0 { action(min(Int(x / segment), 2)) }
    }

    override func accessibilityPerformIncrement() -> Bool { action(min(chosen + 1, 2)); return true }
    override func accessibilityPerformDecrement() -> Bool { action(max(chosen - 1, 0)); return true }
}

/// Stereo sample peaks after the limiter, -48 to 0 dBFS, with a slow-falling hold mark.
final class PeakMeter: Panel {
    private var bars: (l: CGFloat, r: CGFloat, hl: CGFloat, hr: CGFloat) = (0, 0, 0, 0)

    init() {
        super.init(frame: .zero)
        describe(.levelIndicator, "Output level", help: "Output peak, −48 to 0 dBFS. The mark is −3 dB, where the limiter begins.")
    }

    required init?(coder: NSCoder) { nil }

    private static func place(_ v: Float) -> CGFloat { v < 1e-4 ? 0 : CGFloat(min(max(1 + 20 * log10f(v) / 48, 0), 1)) }

    func sync(_ level: (l: Float, r: Float), _ hold: (l: Float, r: Float)) {
        let w = bounds.width * 2
        func px(_ v: Float) -> CGFloat { (Self.place(v) * w).rounded() / 2 }
        let next = (l: px(level.l), r: px(level.r), hl: px(hold.l), hr: px(hold.r))
        if next != bars { bars = next; needsDisplay = true }
    }

    override func draw(_ dirty: NSRect) {
        let c = ctx
        let mark = (1 - 3.0 / 48) * bounds.width
        for (i, b) in [(bars.l, bars.hl), (bars.r, bars.hr)].enumerated() {
            let y = bounds.midY + (i == 0 ? -5.5 : 1.5)
            let well = CGRect(x: 0, y: y, width: bounds.width, height: 4)
            c.setFillColor(Ink.sunk.cgColor)
            c.fill(well)
            c.setFillColor(Ink.bone.cgColor)
            c.fill(CGRect(x: 0, y: y, width: min(b.0, mark), height: 4))
            if b.0 > mark {
                c.setFillColor(Ink.brass.cgColor)
                c.fill(CGRect(x: mark, y: y, width: b.0 - mark, height: 4))
            }
            c.setFillColor(Ink.line2.cgColor)
            c.fill(CGRect(x: mark, y: y, width: 1, height: 4))
            if b.1 > 1 {
                c.setFillColor((b.1 > mark ? Ink.brass : Ink.text).cgColor)
                c.fill(CGRect(x: b.1 - 1, y: y, width: 1, height: 4))
            }
        }
    }
}

/// Two quiet lines: how much of each block's deadline is used, and allocations on the DSP thread.
final class LoadReadout: Panel {
    private var lines = ("", "")
    private var late = false

    init() {
        super.init(frame: .zero)
        describe(.staticText, "Engine load")
    }

    required init?(coder: NSCoder) { nil }

    func sync(_ a: String, _ b: String, late l: Bool, help: String) {
        toolTip = help
        guard lines != (a, b) || late != l else { return }
        lines = (a, b)
        late = l
        setAccessibilityValue("\(a), \(b)")
        needsDisplay = true
    }

    override func draw(_ dirty: NSRect) {
        drawText(lines.0, Face.digits, late ? Ink.clay : Ink.quiet, x: bounds.maxX, midY: bounds.midY - 7, align: .right)
        drawText(lines.1, Face.digits, Ink.faint, x: bounds.maxX, midY: bounds.midY + 7, align: .right)
    }
}