// Deck.swift: the whole faceplate; pianos share an even row, while hero knobs and pedals share six columns.
import AppKit

final class Deck: Panel {
    static let strip: CGFloat = 46
    private static let margin: CGFloat = 20
    /// Section edges from the top: pianos, choosers, knobs, pedals, keys.
    private static let pianosTop: CGFloat = 46, choosersTop: CGFloat = 104, knobsTop: CGFloat = 146

    let piano: Piano
    let board: KeyboardView
    private let overview: OverviewStrip
    private let audio = AudioPill()
    private let output = Chip("Output", framed: false, help: "Output device and buffer size")
    private let midi = Chip("MIDI", framed: false, help: "MIDI input")
    private let load = LoadReadout()
    private let meter = PeakMeter()
    private let gain = Dial(gainSpec, .bare, value: 0)
    private let panic = Chip("Panic", framed: false, help: "Silence everything (⌘.)")
    private let cells = instruments.indices.map(InstrumentCell.init)
    private let presetChip = Chip("", caption: "Preset")
    private let roomChip = Chip("", caption: "Room")
    private let touch = TouchPicker()
    private let voicing = Chip("All 16", help: "Show every voicing knob")
    private var hero: [Dial] = []
    private var drawer: [Dial] = []
    private let pedals: [PedalView]
    private let fit = Chip("Fit 88", help: "Show the whole keyboard (⌘0)")
    private let typing = Chip("Type to play", help: "")
    private let audition = Chip("Audition", help: "Play a voicing on this piano")

    private(set) var showsAll = false
    private var knobsBottom: CGFloat = 250, keysTop: CGFloat = 326
    private var sinceReadout = 1.0
    private var lateSeen: UInt64?
    private var lateGlow = 0.0

    init(_ piano: Piano) {
        self.piano = piano
        board = KeyboardView(piano)
        overview = OverviewStrip(piano, board)
        pedals = (0..<3).map { PedalView($0, piano) }
        super.init(frame: NSRect(x: 0, y: 0, width: 980, height: 520))

        func dial(_ i: Int, _ style: Dial.Style) -> Dial {
            let d = Dial(knobSpecs[i], style, value: piano.knobs[i])
            d.action = { [unowned piano] v in piano.set(knob: i, to: v) }
            return d
        }
        hero = heroKnobs.map { dial($0, .hero) }
        drawer = knobGroups.flatMap { $0.knobs.map { dial($0, .small) } }
        gain.diameter = 26
        gain.action = { [unowned piano] v in piano.set(gain: v) }
        gain.home = 0

        audio.action = { [unowned piano] in piano.toggleAudio() }
        panic.action = { [unowned piano] in piano.panic() }
        touch.action = { [unowned piano] t in piano.choose(touch: t) }
        voicing.action = { [unowned self] in setShowsAll(!showsAll) }
        fit.action = { [unowned self] in toggleFit() }
        typing.action = { [unowned piano] in piano.set(typing: !piano.typing) }
        for (i, c) in cells.enumerated() { c.action = { [unowned piano] in piano.choose(model: i) } }
        output.menuItems = { [unowned self] in outputItems() }
        midi.menuItems = { [unowned self] in midiItems() }
        presetChip.menuItems = { [unowned self] in presetItems() }
        roomChip.menuItems = { [unowned self] in roomItems() }
        audition.menuItems = { [unowned self] in chordItems() }
        midi.lamp = 0
        board.onScroll = { [unowned self] in overview.needsDisplay = true }

        var views: [NSView] = [audio, output, midi, load, meter, gain, panic]
        views.append(contentsOf: cells)
        views.append(contentsOf: [presetChip, roomChip, touch, voicing])
        views.append(contentsOf: hero)
        views.append(contentsOf: drawer)
        views.append(contentsOf: pedals)
        views.append(contentsOf: [overview, fit, typing, audition, board])
        views.forEach(addSubview)
        drawer.forEach { $0.isHidden = true }
        board.first = 9
        sync()
    }

    required init?(coder: NSCoder) { nil }

    // MARK: Layout

    override func setFrameSize(_ s: NSSize) {
        super.setFrameSize(s)
        needsLayout = true
        needsDisplay = true
    }

    override func layout() {
        super.layout()
        let w = bounds.width, h = bounds.height, m = Self.margin
        let column = (w - 2 * m) / 6
        func col(_ i: Int) -> CGFloat { (m + CGFloat(i) * column).rounded() }

        // Keys stop at a playable length; a taller window gives the rest to the knobs.
        let spare = max(0, h - 326 - 18 - 250)
        knobsBottom = (250 + min(spare * 0.6, 80)).rounded()
        keysTop = knobsBottom + 76

        layoutStrip(w)
        let pianoColumn = (w - 2 * m) / CGFloat(cells.count)
        func pianoCol(_ i: Int) -> CGFloat { (m + CGFloat(i) * pianoColumn).rounded() }
        for (i, c) in cells.enumerated() {
            c.frame = NSRect(x: pianoCol(i), y: Self.pianosTop + 1, width: pianoCol(i + 1) - pianoCol(i), height: Self.choosersTop - Self.pianosTop - 1)
        }

        let chooserY = Self.choosersTop + 11, chooserH: CGFloat = 28
        let chooser = w < 900 ? CGFloat(158) : 176
        presetChip.frame = NSRect(x: m, y: chooserY, width: chooser, height: chooserH)
        roomChip.frame = NSRect(x: m + chooser + 8, y: chooserY, width: chooser, height: chooserH)
        touch.frame = NSRect(x: m + 2 * chooser + 32, y: chooserY, width: touch.fitting, height: chooserH)
        voicing.frame = NSRect(x: w - m - voicing.fitting, y: chooserY, width: voicing.fitting, height: chooserH)

        let knobs = NSRect(x: 0, y: Self.knobsTop, width: w, height: knobsBottom - Self.knobsTop)
        let tight = w < 880
        let size = tight ? 46 : min(column * 0.40, 62 + (knobs.height - 104) * 0.3).rounded()
        for (i, d) in hero.enumerated() {
            d.diameter = size
            d.tight = tight
            d.frame = NSRect(x: col(i), y: knobs.minY, width: column - (tight ? 0 : 4), height: knobs.height)
        }
        let group = (w - 2 * m) / 4, half = (group - (tight ? 0 : 14)) / 2
        let rowsTop = knobs.minY + 24, row = min((knobs.height - 28) / 2, 70)
        for (i, d) in drawer.enumerated() {
            let g = CGFloat(i / 4), k = i % 4
            d.diameter = tight ? 26 : min(30 + (row - 38) * 0.35, 40).rounded()
            d.tight = tight
            d.frame = NSRect(x: (m + g * group + CGFloat(k % 2) * half).rounded(), y: rowsTop + CGFloat(k / 2) * row, width: half - 4, height: row)
        }

        for (i, p) in pedals.enumerated() { p.frame = NSRect(x: col(i), y: knobsBottom + 1, width: column - 8, height: 75) }
        let right = col(3)
        overview.frame = NSRect(x: right, y: knobsBottom + 12, width: w - m - right, height: 25)
        let chipY = knobsBottom + 45, chipH: CGFloat = 23
        fit.frame = NSRect(x: right, y: chipY, width: fit.fitting, height: chipH)
        typing.frame = NSRect(x: fit.frame.maxX + 8, y: chipY, width: typing.fitting, height: chipH)
        audition.frame = NSRect(x: w - m - audition.fitting, y: chipY, width: audition.fitting, height: chipH)
        board.frame = NSRect(x: m, y: keysTop, width: w - 2 * m, height: h - keysTop - 18)
    }

    private func layoutStrip(_ w: CGFloat) {
        let h: CGFloat = 28, y = (Self.strip - h) / 2
        let tight = w < 960, narrow = w < 880
        audio.compact = narrow
        var x: CGFloat = narrow ? 92 : 92 + textWidth("Blood Piano", Face.name) + 18
        audio.frame = NSRect(x: x, y: y, width: narrow ? 178 : 236, height: h)
        x = audio.frame.maxX + 6
        output.frame = NSRect(x: x, y: y, width: output.fitting, height: h)
        x = output.frame.maxX
        midi.title = tight ? "MIDI" : midiTitle
        midi.caption = tight ? "" : "MIDI"
        midi.frame = NSRect(x: x, y: y, width: min(midi.fitting, 158), height: h)

        var r = w - Self.margin + 10 // the borderless chip's text, not its padding, meets the margin
        panic.frame = NSRect(x: r - panic.fitting, y: y, width: panic.fitting, height: h)
        r = panic.frame.minX - 6
        gain.frame = NSRect(x: r - 84, y: y, width: 84, height: h)
        r = gain.frame.minX - 14
        let meterWidth: CGFloat = tight ? 56 : 72
        meter.frame = NSRect(x: r - meterWidth, y: y, width: meterWidth, height: h)
        r = meter.frame.minX - 12
        load.frame = NSRect(x: r - 58, y: y, width: 58, height: h)
    }

    override func draw(_ dirty: NSRect) {
        let c = ctx, w = bounds.width, m = Self.margin
        c.ramp(CGPath(rect: bounds, transform: nil), [(0, Ink.oklch(0.180, 0.006, 70)), (0.6, Ink.bg)], top: 0, bottom: bounds.height)
        for y in [Self.pianosTop, Self.choosersTop, knobsBottom] { c.rule(x: 0, y: y, width: w) }
        if w >= 880 { drawText("Blood Piano", Face.name, Ink.text, x: 92, midY: Self.strip / 2) }
        if showsAll {
            let group = (w - 2 * m) / 4
            for (i, g) in knobGroups.enumerated() {
                let x = (m + CGFloat(i) * group).rounded()
                drawText(g.name, Face.small, Ink.faint, x: x, midY: Self.knobsTop + 12)
            }
        }
        let bed = board.frame.insetBy(dx: -3, dy: -3)
        c.fill(round(bed, 6), Ink.oklch(0.10, 0.004, 70))
        c.stroke(round(bed.insetBy(dx: 0.5, dy: 0.5), 6), Ink.line, 1)
    }

    // MARK: Keeping up with the piano

    /// Copies settings into the controls. Each control redraws only if its own value moved.
    func sync() {
        for c in cells { c.chosen = c.index == piano.model }
        presetChip.title = presets[piano.preset].name
        presetChip.marked = piano.edited
        roomChip.title = rooms[piano.room].name
        touch.chosen = piano.touch
        gain.value = piano.gain
        for (list, order) in [(hero, heroKnobs), (drawer, knobGroups.flatMap(\.knobs))] {
            for (d, i) in zip(list, order) {
                d.value = piano.knobs[i]
                d.home = presets[piano.preset].knobs[i]
                d.inert = i == K.roomMix && piano.room == dryRoom ? "Dry" : (isInert(i, on: piano.model) ? "Not used" : nil)
            }
        }
        let base = piano.typeBase
        board.capBase = piano.typing ? base : nil
        typing.title = "Type to play"
        typing.caption = ""
        typing.lit = piano.typing
        typing.toolTip = "A to L play from \(octaveName(base)). Z and X move an octave, Space is the sustain pedal."
        fit.lit = board.fitAll
        voicing.lit = showsAll
        let s = piano.snap
        let ms = Piano.latency(Int(s.buffer_frames), Double(s.sample_rate))
        let reading = String(format: "%g kHz · %df · %.1f ms", Double(s.sample_rate) / 1000, s.buffer_frames, ms)
        audio.sync(piano.audio, reading, help: audioHelp(ms))
        needsLayout = true
    }

    private func audioHelp(_ ms: Double) -> String {
        switch piano.audio {
        case .ready: return "Audio opens when you play the first note, or click to open it now."
        case .on:
            let far = piano.snap.device_ms
            return String(format: "%@\n%.1f ms IO buffer + %.1f ms DSP block", piano.deviceName, ms / 2, ms / 2) +
                (far > 0.05 ? String(format: "\nThe device reports %.1f ms more of its own", far) : "")
        case .failed: return piano.problem
        case .silent: return "BLOOD_SOUND_SILENT=1 is set, so no output is opened."
        case .starting, .off: return ""
        }
    }

    private var midiTitle: String {
        if piano.midiPick != 0 { return pickedMidiName }
        return piano.snap.midi_sources == 0 ? "No devices" : "All sources"
    }
    private var pickedMidiName = "Not connected"

    func setMidi(name: String) { pickedMidiName = name; needsLayout = true }

    func setShowsAll(_ on: Bool) {
        showsAll = on
        hero.forEach { $0.isHidden = on }
        drawer.forEach { $0.isHidden = !on }
        needsDisplay = true
        sync()
    }

    func toggleFit() {
        board.fitAll.toggle()
        overview.needsDisplay = true
        sync()
    }

    /// Lifts whatever the mouse was holding; a no-op unless a mouse-up went missing.
    func letGo() {
        board.lift()
        pedals.forEach { $0.letGo() }
    }

    /// Lights, pedals, and meters: polled at 60 Hz, redrawn only where something moved.
    func tick(_ dt: Double) {
        board.refresh()
        overview.refresh()
        pedals.forEach { $0.refresh() }
        meter.sync(piano.level, piano.hold)
        midi.lamp = piano.midiLamp
        sinceReadout += dt
        guard sinceReadout > 0.25 else { return }
        sinceReadout = 0
        let s = piano.snap
        if piano.audio == .on {
            // Tint the readout for a moment when a deadline is missed, not for the rest of the session.
            let late = s.underruns + s.late_blocks
            lateGlow = lateSeen.map { late > $0 } == true ? 2 : max(0, lateGlow - 0.25)
            lateSeen = late
            load.sync("\(Int((piano.cpu * 100).rounded()))% CPU", s.allocs_counted ? "\(s.allocs) alloc\(s.allocs == 1 ? "" : "s")" : "allocs n/a", late: lateGlow > 0,
                      help: "Share of each audio block spent rendering; worst \(Int((s.cpu_max * 100).rounded()))%.\n\(s.late_blocks) late blocks, \(s.underruns) dropouts" +
                          (s.allocs_counted ? ", \(s.allocs) allocations on the audio thread." : ".\nAllocations are not counted while another tool logs malloc."))
        } else {
            lateSeen = nil
            lateGlow = 0
            load.sync("", "", late: false, help: "")
        }
    }

    // MARK: Menus

    private func outputItems() -> [NSMenuItem] {
        var raw = [BpDevice](repeating: BpDevice(), count: 48)
        let count = Int(bp_devices(&raw, 48)) // on its own line: `raw` must be read after the call fills it
        let devices = raw.prefix(count)
        var items = [NSMenuItem.sectionHeader(title: "Output")]
        let standard = devices.first { $0.is_default }
        items.append(Pick(standard.map { "System Default (\(cString($0.name)))" } ?? "System Default", on: piano.outputUID.isEmpty) { [unowned piano] in
            piano.choose(output: "", buffer: piano.bufferPick)
        })
        for d in devices {
            let uid = cString(d.uid), title = "\(cString(d.name)), \(String(format: "%g", d.sample_rate / 1000)) kHz"
            // Without an ID it can't be asked for by name: an empty one means the system default.
            guard !uid.isEmpty else { items.append(Pick.note(title)); continue }
            items.append(Pick(title, on: uid == piano.outputUID) { [unowned piano] in
                piano.choose(output: uid, buffer: piano.bufferPick)
            })
        }
        items.append(.separator())
        items.append(.sectionHeader(title: "Buffer"))
        let current = devices.first { piano.outputUID.isEmpty ? $0.is_default : cString($0.uid) == piano.outputUID } ?? standard
        let devRate = current?.sample_rate ?? 0
        let rate = devRate > 0 ? devRate : (piano.snap.sample_rate > 0 ? Double(piano.snap.sample_rate) : 0)
        items.append(Pick("Leave as Is", on: piano.bufferPick == 0) { [unowned piano] in piano.choose(output: piano.outputUID, buffer: 0) })
        for f in [64, 128, 256, 512] {
            let label = rate > 0 ? String(format: "%d Frames, %.1f ms", f, Piano.latency(f, rate)) : "\(f) Frames"
            items.append(Pick(label, on: piano.bufferPick == f) { [unowned piano] in
                piano.choose(output: piano.outputUID, buffer: f)
            })
        }
        return items
    }

    private func midiItems() -> [NSMenuItem] {
        var raw = [BpMidiSource](repeating: BpMidiSource(), count: 64)
        let count = Int(bp_midi_sources(&raw, 64))
        let sources = raw.prefix(count)
        var items: [NSMenuItem] = [Pick("All Sources", on: piano.midiPick == 0) { [unowned piano] in piano.choose(midi: 0) }]
        for s in sources {
            let name = cString(s.name)
            guard s.uid != 0 else { items.append(Pick.note(name)); continue } // 0 stands for all sources
            items.append(Pick(name, on: s.uid == piano.midiPick) { [unowned self] in piano.choose(midi: s.uid); setMidi(name: name) })
        }
        items.append(.separator())
        items.append(Pick.note(sources.isEmpty ? "Plug in a keyboard any time" : "New devices connect on their own"))
        items.append(Pick.note("Other apps can send to “Blood Piano”"))
        return items
    }

    func presetItems() -> [NSMenuItem] {
        var items: [NSMenuItem] = []
        if piano.edited {
            items = [Pick("Revert to \(presets[piano.preset].name)") { [unowned piano] in piano.choose(preset: piano.preset) }, .separator()]
        }
        for (i, p) in presets.enumerated() {
            if i == firstElectricPreset { items.append(.separator()) }
            items.append(Pick(p.name, on: i == piano.preset) { [unowned piano] in piano.choose(preset: i) })
        }
        return items
    }

    func roomItems() -> [NSMenuItem] {
        rooms.enumerated().map { i, r in Pick(r.name, on: i == piano.room) { [unowned piano] in piano.choose(room: i) } }
    }

    func chordItems() -> [NSMenuItem] {
        chords.enumerated().map { i, c in Pick(c.name) { [unowned self] in board.reveal(c.notes.min()!...c.notes.max()!); piano.audition(i) } }
    }

    // MARK: Title bar

    override func mouseDown(with event: NSEvent) {
        guard convert(event.locationInWindow, from: nil).y < Self.strip else { return }
        if event.clickCount == 2 { window?.performZoom(nil) } else { window?.performDrag(with: event) }
    }
}

/// Reads a fixed-size C string field.
func cString<T>(_ field: T) -> String {
    withUnsafeBytes(of: field) { raw in String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self) }
}