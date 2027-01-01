// Piano.swift: everything the window shows and every gesture it accepts, without any drawing.
import AppKit

final class Piano {
    /// One key as the eye should see it. `light` is the brass glow, `dip` how far the key is down.
    struct Key {
        var ui = 0
        var velocity: Float = 0
        var struck = false
        var down = false
        var ringing = false
        var light: Float = 0
        var dip: Float = 0
    }

    enum Audio { case ready, starting, on, off, failed, silent }

    /// Nil once `shutdown()` has run. Every `bp_*` call accepts that and does nothing.
    private(set) var engine: OpaquePointer?
    private(set) var snap = BpSnapshot()
    private(set) var audio = Audio.ready
    private(set) var deviceName = ""
    private(set) var problem = ""

    private(set) var model = 0
    private(set) var preset = 1
    private(set) var room = builtInRoom
    private(set) var touch = 1
    private(set) var gain: Float = 0
    private(set) var knobs = presets[1].knobs

    private(set) var keys = [Key](repeating: Key(), count: 128)
    private(set) var latched = [false, false, false]
    private(set) var cpu: Float = 0
    private(set) var level: (l: Float, r: Float) = (0, 0)
    private(set) var hold: (l: Float, r: Float) = (0, 0)
    private(set) var midiLamp: Float = 0

    var typing = true
    private(set) var typeOctave = 4
    private(set) var outputUID = ""
    private(set) var bufferPick = 0
    private(set) var midiPick: Int32 = 0

    /// Called when a setting, status, or label changed; key lights and meters are polled instead.
    var onChange: () -> Void = {}
    var persists = false

    private var velocities = [UInt8](repeating: 0, count: 128)
    private var hits = [UInt8](repeating: 0, count: 128)
    private var seenHits = [UInt8](repeating: 0, count: 128)
    private var captured = Set<Int>()
    private var sostenutoDown = false
    private var typed: [UInt16: Int] = [:]
    private var spaceDown = false
    private var chord: [Int] = []
    private var take = 0
    private var later: [(due: Double, run: () -> Void)] = []
    private var clock = 0.0
    private var whenOn: (() -> Void)?
    /// Asked to stop, though the engine still reads On while it fades out.
    private var closing = false
    private var holdClock: (l: Double, r: Double) = (0, 0)
    private var saveDue: Double?

    init() {
        guard let e = bp_create() else { fatalError("Blood Piano could not start its engine thread.") }
        engine = e
        pushSettings()
        poll()
    }

    deinit { shutdown() }

    /// Safe to call twice, and safe to keep using the piano afterwards: it just makes no sound.
    func shutdown() {
        guard let e = engine else { return }
        save()
        engine = nil
        bp_destroy(e)
    }

    // MARK: Sound

    private func pushSettings() {
        var s = BpSettings(model: UInt32(model), preset: UInt32(preset), room: UInt32(room),
                           gain_db: gain, vel_gamma: touches[touch].gamma)
        bp_configure(engine, &s, knobs)
    }

    private func changed() {
        saveDue = clock + 0.6
        onChange()
    }

    func choose(model m: Int) {
        guard instruments.indices.contains(m), m != model else { return }
        model = m
        pushSettings()
        bp_rebuild(engine)
        changed()
    }

    func choose(preset p: Int) {
        guard presets.indices.contains(p) else { return }
        preset = p
        for i in 0..<K.count where knobs[i] != presets[p].knobs[i] {
            knobs[i] = presets[p].knobs[i]
            bp_set_knob(engine, UInt32(i), knobs[i])
        }
        pushSettings()
        changed()
    }

    func choose(room r: Int) {
        guard rooms.indices.contains(r), r != room else { return }
        room = r
        // A preset recorded close and dry would make the new room inaudible. The running engine has to
        // hear about it too, because the one that replaces it starts from what that engine last played.
        if r != dryRoom && knobs[K.roomMix] < 0.005 {
            knobs[K.roomMix] = measuredRoomMix
            bp_set_knob(engine, UInt32(K.roomMix), measuredRoomMix)
        }
        pushSettings()
        bp_rebuild(engine)
        changed()
    }

    func choose(touch t: Int) {
        guard touches.indices.contains(t) else { return }
        touch = t
        bp_set_touch(engine, touches[t].gamma)
        changed()
    }

    func set(knob i: Int, to v: Float) {
        let s = knobSpecs[i]
        knobs[i] = min(max(v, s.lo), s.hi)
        bp_set_knob(engine, UInt32(i), knobs[i])
        changed()
    }

    func set(gain db: Float) {
        gain = min(max(db, gainSpec.lo), gainSpec.hi)
        bp_set_gain(engine, gain)
        changed()
    }

    var edited: Bool { knobs != presets[preset].knobs }

    // MARK: Audio and MIDI

    private var playing: Bool { (audio == .on || audio == .starting) && !closing }

    func startAudio() {
        closing = false
        bp_start(engine)
        adopt(bp_state(engine))
        onChange()
    }

    func stopAudio() {
        releaseEverything()
        closing = audio == .on || audio == .starting
        bp_stop(engine)
        onChange()
    }

    func toggleAudio() { playing ? stopAudio() : startAudio() }

    func choose(output uid: String, buffer: Int) {
        outputUID = uid
        bufferPick = buffer
        bp_set_output(engine, uid, UInt32(buffer))
        changed()
    }

    func choose(midi uid: Int32) {
        midiPick = uid
        bp_midi_select(engine, uid)
        changed()
    }

    /// Our own delay: one CoreAudio buffer plus the one block the DSP thread stays ahead.
    static func latency(_ frames: Int, _ rate: Double) -> Double { rate > 0 ? 2000 * Double(frames) / rate : 0 }

    // MARK: Playing

    func press(_ n: Int, _ v: Float) {
        guard keyRange.contains(n) else { return }
        keys[n].ui += 1
        keys[n].velocity = v
        keys[n].struck = true
        if !playing && audio != .silent { startAudio() } // first, so the note has a start to wait for
        bp_note_on(engine, UInt8(n), v)
    }

    func release(_ n: Int) {
        guard keyRange.contains(n), keys[n].ui > 0 else { return }
        keys[n].ui -= 1
        bp_note_off(engine, UInt8(n))
    }

    func tap(_ n: Int, _ v: Float, for seconds: Double) {
        press(n, v)
        after(seconds) { [weak self] in self?.release(n) }
    }

    func after(_ seconds: Double, _ run: @escaping () -> Void) { later.append((clock + seconds, run)) }

    func pedal(_ which: Int, _ depth: Float) { bp_pedal(engine, Int32(which), depth) }
    func latch(_ which: Int, _ on: Bool) { latched[which] = on; onChange() }

    func panic() {
        forgetNotes()
        latched = [false, false, false]
        bp_panic(engine)
        onChange()
    }

    private func forgetNotes() {
        later.removeAll()
        whenOn = nil
        typed.removeAll()
        spaceDown = false
        chord.removeAll()
        captured.removeAll()
        for n in keyRange { keys[n].ui = 0; keys[n].ringing = false }
    }

    private func releaseEverything() {
        for n in keyRange { while keys[n].ui > 0 { release(n) } }
        for p in 0..<3 where latched[p] { latched[p] = false; pedal(p, 0) }
        if spaceDown { liftSpace() }
        forgetNotes()
    }

    /// Rolls a voicing from the bottom up, the way a hand would, then lets it go. A newer audition
    /// takes over from this one, wherever it had got to.
    func audition(_ index: Int) {
        endChord()
        take += 1
        let mine = take, notes = chords[index].notes
        let play = { [weak self] in
            guard let self else { return }
            func step(_ at: Double, _ run: @escaping (Piano) -> Void) {
                self.after(at) { [weak self] in
                    if let self, self.take == mine { run(self) }
                }
            }
            for (i, n) in notes.enumerated() {
                step(Double(i) * 0.052) {
                    $0.chord.append(n)
                    $0.press(n, 0.42 + 0.035 * Float(i))
                }
            }
            step(3.4) { $0.endChord() }
        }
        if !playing && audio != .silent { startAudio() }
        if audio == .on || audio == .silent { play() } else { whenOn = play }
    }

    private func endChord() {
        chord.forEach(release)
        chord.removeAll()
    }

    // MARK: Typing

    static let typeMap: [UInt16: Int] = [
        0: 0, 13: 1, 1: 2, 14: 3, 2: 4, 3: 5, 17: 6, 5: 7, 16: 8, 4: 9, 32: 10, 38: 11, 40: 12, 31: 13, 37: 14,
    ]
    static let typeCaps = ["A", "W", "S", "E", "D", "F", "T", "G", "Y", "H", "U", "J", "K", "O", "L"]
    private static let space: UInt16 = 49, z: UInt16 = 6, x: UInt16 = 7

    var typeBase: Int { (typeOctave + 1) * 12 }

    func shiftOctave(_ by: Int) {
        let next = min(max(typeOctave + by, 1), 7)
        guard next != typeOctave else { return }
        releaseTyped()
        typeOctave = next
        changed()
    }

    /// Physical key codes, so the shape under the hand is the same on every keyboard layout.
    func keyDown(_ code: UInt16) -> Bool {
        guard typing else { return false }
        if let step = Self.typeMap[code] {
            guard typed[code] == nil else { return true }
            typed[code] = typeBase + step
            press(typeBase + step, 0.66)
        } else if code == Self.space {
            spaceDown = true
            pedal(Int(BP_SUSTAIN), 1)
        } else if code == Self.z {
            shiftOctave(-1)
        } else if code == Self.x {
            shiftOctave(1)
        } else {
            return false
        }
        return true
    }

    func keyUp(_ code: UInt16) -> Bool {
        if let n = typed.removeValue(forKey: code) { release(n); return true }
        if code == Self.space && spaceDown { liftSpace(); return true }
        return typing && (Self.typeMap[code] != nil || code == Self.z || code == Self.x)
    }

    func releaseTyped() {
        typed.values.forEach(release)
        typed.removeAll()
        if spaceDown { liftSpace() }
    }

    private func liftSpace() {
        spaceDown = false
        if !latched[Int(BP_SUSTAIN)] { pedal(Int(BP_SUSTAIN), 0) }
    }

    func set(typing on: Bool) {
        releaseTyped()
        typing = on
        changed()
    }

    // MARK: The 60 Hz tick

    func tick(_ dt: Double) {
        clock += dt
        let before = snap
        let was = audio
        poll()

        if snap.midi_wake && audio == .ready { startAudio() }
        if audio == .failed { whenOn = nil }
        if audio == .on, let go = whenOn { whenOn = nil; after(0.08, go) }
        var relabel = audio != was || snap.midi_sources != before.midi_sources ||
            snap.buffer_frames != before.buffer_frames || snap.sample_rate != before.sample_rate
        // A pedal that MIDI let go, or that was latched all the way up, is not held by its latch.
        let silenced = snap.silence_seq != before.silence_seq
        for (p, depth) in [snap.pedal.0, snap.pedal.1, snap.pedal.2].enumerated() where latched[p] && (silenced || depth == 0) {
            latched[p] = false
            relabel = true
        }
        if snap.program_seq != before.program_seq, instruments.indices.contains(Int(snap.program)), Int(snap.program) != model {
            model = Int(snap.program)
            pushSettings()
            bp_rebuild(engine) // does nothing if the engine already made this change itself
            relabel = true
        }
        if snap.bright_seq != before.bright_seq { mirror(K.hammer, snap.bright); relabel = true }
        if snap.mod_seq != before.mod_seq {
            mirror(instruments[model].electric ? K.tremolo : K.felt, snap.mod)
            relabel = true
        }
        // A new engine is primed with what the last one heard, which may be older than the numbers on
        // screen. This count moves once it is playing, so the old engine can't swallow the correction.
        if snap.swaps != before.swaps { bp_resync(engine) }

        let due = later.filter { $0.due <= clock }.sorted { $0.due < $1.due }
        later.removeAll { $0.due <= clock }
        due.forEach { $0.run() }

        light(Float(dt))
        meter(Float(dt), activity: snap.midi_activity != before.midi_activity)
        if let s = saveDue, clock >= s { save() }
        if relabel { onChange() }
    }

    private func mirror(_ knob: Int, _ v: Float) {
        knobs[knob] = min(max(v, knobSpecs[knob].lo), knobSpecs[knob].hi)
        pushSettings()
    }

    /// Only `tick` polls: a poll consumes peaks, strikes, and counters that the tick compares.
    private func poll() {
        velocities.withUnsafeMutableBufferPointer { v in
            hits.withUnsafeMutableBufferPointer { h in
                bp_poll(engine, &snap, v.baseAddress, h.baseAddress)
            }
        }
        adopt(snap.state)
    }

    private func adopt(_ code: Int32) {
        let state: Audio
        switch code {
        case Int32(BP_STARTING): state = .starting
        case Int32(BP_ON): state = .on
        case Int32(BP_OFF): state = .off
        case Int32(BP_FAILED): state = .failed
        case Int32(BP_SILENT): state = .silent
        default: state = .ready
        }
        if state != .on && state != .starting { closing = false }
        if state != audio {
            audio = state
            deviceName = readString(bp_device_name)
            problem = state == .failed ? readString(bp_error_text) : ""
        }
    }

    private func readString(_ get: (OpaquePointer?, UnsafeMutablePointer<CChar>?, Int) -> Void) -> String {
        var buf = [CChar](repeating: 0, count: 192)
        get(engine, &buf, buf.count)
        return String(cString: buf)
    }

    private func light(_ dt: Float) {
        let sostenuto = snap.pedal.1 >= 0.5
        if sostenuto && !sostenutoDown { captured = Set(keyRange.filter { keys[$0].down }) }
        if !sostenuto { captured.removeAll() }
        sostenutoDown = sostenuto
        let damped = snap.pedal.2 < 0.3
        for n in keyRange {
            var k = keys[n]
            let midi = Float(velocities[n]) / 127
            let struck = k.struck || hits[n] != seenHits[n]
            seenHits[n] = hits[n]
            k.struck = false
            let wasDown = k.down
            k.down = k.ui > 0 || midi > 0
            if struck {
                k.light = 0.40 + 0.60 * max(midi, k.ui > 0 ? k.velocity : 0, midi == 0 ? k.velocity : 0)
                k.dip = 1
                k.ringing = false
            }
            if k.down {
                k.dip = 1
                k.light = max(k.light * expf(-dt / 5), 0.34)
            } else {
                k.dip = k.dip < 0.02 ? 0 : k.dip * expf(-dt / 0.030)
                if wasDown || struck { k.ringing = !damped || captured.contains(n); k.light *= k.ringing ? 0.62 : 1 }
                if k.ringing && damped && !captured.contains(n) { k.ringing = false }
                k.light *= expf(-dt / (k.ringing ? 3.5 : 0.07))
                if k.light < 0.015 { k.light = 0; k.ringing = false }
            }
            keys[n] = k
        }
    }

    private func meter(_ dt: Float, activity: Bool) {
        cpu += (snap.cpu - cpu) * (1 - expf(-dt / 0.35))
        midiLamp = activity ? 1 : max(0, midiLamp - dt / 0.18)
        func fall(_ now: Float, _ peak: Float) -> Float { max(peak, now * expf(-dt / 0.16)) }
        level = (fall(level.l, snap.peak_l), fall(level.r, snap.peak_r))
        func keep(_ h: Float, _ v: Float, _ since: inout Double) -> Float {
            if v >= h { since = clock; return v }
            return clock - since > 1.1 ? h * expf(-dt / 0.35) : h
        }
        hold.l = keep(hold.l, level.l, &holdClock.l)
        hold.r = keep(hold.r, level.r, &holdClock.r)
    }

    // MARK: Remembering

    private func save() {
        saveDue = nil
        guard persists else { return }
        UserDefaults.standard.set([
            "model": model, "preset": preset, "room": room, "touch": touch, "gain": Double(gain),
            "knobs": knobs.map(Double.init), "typing": typing, "octave": typeOctave,
            "output": outputUID, "buffer": bufferPick, "midi": Int(midiPick),
        ] as [String: Any], forKey: "piano")
    }

    func restore(_ saved: [String: Any]? = UserDefaults.standard.dictionary(forKey: "piano")) {
        guard let d = saved else { return }
        func int(_ k: String, _ range: Range<Int>, _ fallback: Int) -> Int {
            guard let v = d[k] as? Int, range.contains(v) else { return fallback }
            return v
        }
        model = int("model", instruments.indices, model)
        preset = int("preset", presets.indices, preset)
        room = int("room", rooms.indices, room)
        touch = int("touch", touches.indices, touch)
        let db = Float(d["gain"] as? Double ?? 0)
        gain = db.isFinite ? min(max(db, gainSpec.lo), gainSpec.hi) : 0
        knobs = presets[preset].knobs
        if let k = d["knobs"] as? [Double], k.count == K.count {
            for i in 0..<K.count where k[i].isFinite { knobs[i] = min(max(Float(k[i]), knobSpecs[i].lo), knobSpecs[i].hi) }
        }
        typing = d["typing"] as? Bool ?? typing
        typeOctave = int("octave", 1..<8, typeOctave)
        outputUID = d["output"] as? String ?? ""
        bufferPick = [64, 128, 256, 512].contains(d["buffer"] as? Int ?? 0) ? d["buffer"] as! Int : 0
        midiPick = Int32(truncatingIfNeeded: d["midi"] as? Int ?? 0)
        bp_set_output(engine, outputUID, UInt32(bufferPick))
        pushSettings()
    }
}