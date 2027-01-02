// SelfTest.swift: `--selftest` and `--preview`. Both drive the real controller and DSP worker through
// a simulated IO callback. Neither shows a window, opens CoreAudio, or opens CoreMIDI.
import AppKit

final class SelfTest {
    private var failures = 0

    func check(_ ok: Bool, _ what: String) {
        print("  [\(ok ? "PASS" : "FAIL")] \(what)")
        if !ok { failures += 1 }
    }

    /// Ticks the controller until `done`, since the control thread works in the background.
    @discardableResult
    func wait(_ p: Piano, _ seconds: Double = 4, until done: () -> Bool) -> Bool {
        let end = CACurrentMediaTime() + seconds
        while CACurrentMediaTime() < end {
            p.tick(0.004)
            if done() { return true }
            usleep(4000)
        }
        return false
    }

    func pump(_ p: Piano, _ blocks: UInt32, paced: Bool = false) -> (ok: Bool, peak: Float, rms: Double) {
        var peak: Float = 0, rms = 0.0
        let ok = bp_sim_pump(p.engine, blocks, paced, &peak, &rms)
        p.tick(Double(blocks) * 128 / 48000)
        return (ok, peak, rms)
    }

    private func render(_ model: Int, _ preset: Int, _ room: Int, _ knobs: [Float]?, blocks: Int = 96) -> (ok: Bool, audio: [Float], allocs: UInt64) {
        var s = BpSettings(model: UInt32(model), preset: UInt32(preset), room: UInt32(room), gain_db: 0, vel_gamma: 1)
        var l = [Float](repeating: 0, count: blocks * 128), r = l
        var allocs: UInt64 = 0
        let ok: Bool
        if let knobs {
            ok = bp_render_offline(&s, knobs, UInt32(blocks), &l, &r, &allocs)
        } else {
            ok = bp_render_offline(&s, nil, UInt32(blocks), &l, &r, &allocs)
        }
        return (ok, l + r, allocs)
    }

    /// Residual of `b` against `a` in dB; -200 when identical.
    private func residual(_ a: [Float], _ b: [Float]) -> Double {
        var e = 0.0, s = 0.0
        for (x, y) in zip(a, b) { e += Double(x - y) * Double(x - y); s += Double(x) * Double(x) }
        return e == 0 ? -200 : 10 * log10(e / max(s, 1e-20))
    }

    func run() -> Int32 {
        print("Blood Piano --selftest (silent: simulated IO, no window, no CoreAudio, no CoreMIDI)")
        tables()
        presetParity()
        knobMatrix()
        roomsOffline()
        live()
        regressions()
        print("selftest: \(failures == 0 ? "ALL PASS" : "FAILED") (\(failures) failure\(failures == 1 ? "" : "s"))")
        return failures == 0 ? 0 : 1
    }

    private func tables() {
        func names<T>(_ field: T, _ count: Int32) -> [String] {
            withUnsafePointer(to: field) { p in
                p.withMemoryRebound(to: UnsafePointer<CChar>.self, capacity: Int(count)) { q in
                    (0..<Int(count)).map { String(cString: q[$0]) }
                }
            }
        }
        check(bs_piano_model_count() == 7 && bs_piano_knob_count() == 16, "engine reports 7 pianos and 16 knobs")
        check(names(k_models, Int32(MODEL_COUNT)) == instruments.map(\.key) && names(k_presets, Int32(PRESET_COUNT)) == presets.map(\.key) &&
              names(k_rooms, Int32(ROOM_COUNT)) == rooms.map(\.key) && names(k_knobs, Int32(KNOB_COUNT)) == knobSpecs.map(\.key),
              "7 pianos, 9 presets, 10 rooms, 16 knobs match the host's tables by name and order")
        var trip: Float = 0
        for s in knobSpecs + [gainSpec] {
            for i in 0...40 {
                let v = s.lo + (s.hi - s.lo) * Float(i) / 40
                trip = max(trip, abs(s.value(s.fraction(v)) - v) / (s.hi - s.lo))
            }
        }
        check(trip < 1e-5, String(format: "every dial position reads back its own value (worst %.1e of range)", trip))
        let shown = Set(knobGroups.flatMap(\.knobs))
        check(shown.count == 16 && knobGroups.allSatisfy { $0.knobs.count == 4 }, "the drawer shows each of the 16 knobs once, 4 by 4")
    }

    /// The engine re-voices only when a knob differs from its own preset, so sending the 16 numbers
    /// this app shows must leave the render bit-identical, and nudging any one of them must not.
    private func presetParity() {
        for (p, preset) in presets.enumerated() {
            var exact = true, live = -200.0
            var noticed = Set<Int>()
            for model in [0, 4] {
                let engine = render(model, p, builtInRoom, nil, blocks: 48)
                let shown = render(model, p, builtInRoom, preset.knobs, blocks: 48)
                exact = exact && engine.ok && shown.ok && engine.audio == shown.audio && engine.audio.contains { abs($0) > 0.01 }
                live = max(live, residual(engine.audio, render(model, 0, builtInRoom, preset.knobs, blocks: 48).audio))
                for k in 0..<K.count where !isInert(k, on: model) {
                    var off = preset.knobs
                    let s = knobSpecs[k], step = (s.hi - s.lo) * 0.01
                    off[k] += off[k] + step > s.hi ? -step : step
                    if render(model, p, builtInRoom, off, blocks: 48).audio != engine.audio { noticed.insert(k) }
                }
            }
            let blind = (0..<K.count).filter { !noticed.contains($0) }
            // A tremolo rate or stretch with nothing to act on in this preset cannot be heard at all.
            let explained = blind.allSatisfy { $0 == K.rate && preset.knobs[K.tremolo] == 0 }
            check(exact && explained && live < -40, String(format: "preset %@: the 16 shown values are bit-exact; %d of 16 one-percent nudges detected; loading it from Nominal lands within %.0f dB",
                                                          preset.key, noticed.count, live))
        }
    }

    private func knobMatrix() {
        for (m, piano) in instruments.enumerated() {
            var base = presets[0].knobs
            // Give depth and rate something to modulate, and width a room to spread.
            base[K.tremolo] = 0.4
            base[K.roomMix] = 0.2
            base[K.inharmonicity] = 0.8
            let reference = render(m, 0, builtInRoom, base)
            var dead: [Int] = []
            for k in 0..<K.count {
                var turned = base
                let f = knobSpecs[k].fraction(base[k])
                turned[k] = knobSpecs[k].value(f > 0.5 ? f - 0.4 : f + 0.4)
                let r = render(m, 0, builtInRoom, turned)
                if !r.ok || residual(reference.audio, r.audio) < -90 { dead.append(k) }
            }
            let expected = (0..<K.count).filter { isInert($0, on: m) }
            check(reference.ok && dead == expected, "\(piano.key): \(16 - dead.count) knobs change the sound; \(expected.map { knobSpecs[$0].name }.joined(separator: ", ")) marked not used" +
                  (dead == expected ? "" : ", but silent knobs were \(dead.map { knobSpecs[$0].name })"))
        }
    }

    private func roomsOffline() {
        let dry = render(0, 1, dryRoom, presets[1].knobs)
        var ok = dry.ok && dry.allocs == 0, notes: [String] = []
        for r in rooms.indices.dropFirst() {
            let wet = render(0, 1, r, presets[1].knobs)
            let d = residual(dry.audio, wet.audio)
            ok = ok && wet.ok && wet.allocs == 0 && d > -45
            notes.append(String(format: "%@ %.0f dB", rooms[r].key, d))
        }
        check(ok, "rooms add to the dry piano, 0 allocs: \(notes.joined(separator: ", "))")
    }

    private func live() {
        let p = Piano()
        _ = bp_use_sim(p.engine, 48000, 128)
        p.tick(0)
        check(p.audio == .ready && p.snap.sample_rate == 0, "opens Ready with no engine and no device")

        // A tap that starts and ends before audio exists must still sound at its real length.
        p.press(60, 0.8)
        usleep(90_000)
        p.release(60)
        check(wait(p) { p.audio == .on }, "the first note opens audio")
        let head = pump(p, 32, paced: true), rest = pump(p, 60, paced: true)
        check(head.ok && rest.ok && head.peak > 0.02, String(format: "a 90 ms tap made before audio opened is heard in full (peak %.3f)", max(head.peak, rest.peak)))
        check(abs(Piano.latency(Int(p.snap.buffer_frames), Double(p.snap.sample_rate)) - 5.333) < 0.01, "128 frames at 48 kHz reads as 5.3 ms")

        // Every piano, swapped while running.
        for m in [1, 2, 3, 4, 5, 6, 0] {
            let swaps = p.snap.swaps
            p.choose(model: m)
            let swapped = wait(p) { p.snap.swaps != swaps }
            _ = pump(p, 6)
            p.press(57, 0.7)
            let s = pump(p, 40)
            p.release(57)
            _ = pump(p, 30)
            check(swapped && s.ok && s.peak > 0.02 && s.peak < 0.945 && p.model == m, String(format: "%@ swaps in and plays (peak %.3f)", instruments[m].key, s.peak))
        }
        var roomsOK = true
        for r in [0, 2, 3, 4, 5, 6, 7, 8, 9, 1] {
            let swaps = p.snap.swaps
            p.choose(room: r)
            roomsOK = wait(p) { p.snap.swaps != swaps } && roomsOK
            _ = pump(p, 6)
            p.press(48, 0.6)
            let s = pump(p, 24)
            p.release(48)
            roomsOK = roomsOK && s.ok && s.peak > 0.02
        }
        check(roomsOK, "all 10 rooms swap in and play")

        var presetsOK = true
        for i in presets.indices {
            p.choose(preset: i)
            p.press(64, 0.5)
            let s = pump(p, 16)
            p.release(64)
            presetsOK = presetsOK && s.ok && s.peak > 0.005 && p.knobs == presets[i].knobs && !p.edited
        }
        check(presetsOK, "all 9 presets load while playing and the 16 knobs show their exact values")
        for i in 0..<K.count {
            for f in stride(from: Float(0), through: 1, by: 0.25) { p.set(knob: i, to: knobSpecs[i].value(f)); _ = pump(p, 1) }
        }
        p.set(gain: -3)
        p.choose(touch: 2)
        let swept = p.edited
        p.choose(preset: 1)
        p.choose(touch: 1)
        p.set(gain: 0)
        check(swept && !p.edited && pump(p, 8).ok, "16 knobs, gain, and touch sweep while running, and the preset restores them")

        // Pedals, sustained lights, and the 88-key state the drawing reads.
        p.panic()
        _ = pump(p, 8)
        p.press(60, 0.9)
        p.pedal(Int(BP_SUSTAIN), 1)
        _ = pump(p, 40)
        p.release(60)
        let held = pump(p, 60)
        let lit = p.keys[60].ringing && p.keys[60].light > 0.1 && !p.keys[60].down
        p.pedal(Int(BP_SUSTAIN), 0)
        _ = pump(p, 120)
        let damped = pump(p, 20)
        for _ in 0..<60 { p.tick(0.016) }
        check(held.rms > 4 * damped.rms && lit && p.keys[60].light == 0, String(format: "sustain holds the note and its light, then damps both (rms %.4f to %.5f)", held.rms, damped.rms))
        p.pedal(Int(BP_SUSTAIN), 0.45)
        p.tick(0.016)
        check(abs(p.snap.pedal.2 - 0.45) < 1e-6, "half-pedal reads back as 45%")
        p.pedal(Int(BP_SUSTAIN), 0)

        // MIDI, injected below CoreMIDI.
        bp_midi_inject(p.engine, 0x90, 72, 101)
        bp_midi_inject(p.engine, 0xB0, 64, 64)
        bp_midi_inject(p.engine, 0xB0, 74, 127)
        p.tick(0.016)
        let on = p.keys[72].down && p.snap.midi_activity == 3 && abs(p.snap.pedal.2 - 64.0 / 127) < 1e-6 && p.knobs[K.hammer] == 1
        let loud = pump(p, 24)
        bp_midi_inject(p.engine, 0x80, 72, 64)
        bp_midi_inject(p.engine, 0xB0, 64, 0)
        p.tick(0.016)
        check(on && loud.peak > 0.02 && !p.keys[72].down, "MIDI notes, half-pedal, and CC 74 reach the engine, keys, and knobs")
        bp_midi_inject(p.engine, 0x90, 80, 90)
        bp_midi_inject(p.engine, 0x80, 80, 64)
        p.tick(0.016)
        check(p.keys[80].light > 0.2 && !p.keys[80].down, "a MIDI note shorter than one frame still lights its key")
        let beforeRhodes = p.snap.swaps
        bp_midi_inject(p.engine, 0xC0, 4, 0)
        _ = pump(p, 4)
        check(wait(p) { p.model == 4 && p.snap.swaps != beforeRhodes }, "Program Change 4 selects the Rhodes")
        let rhodes = p.snap.swaps
        p.choose(model: 0)
        check(wait(p) { p.snap.swaps != rhodes }, "and the grand comes back")

        // Typing.
        _ = p.keyDown(0); _ = p.keyDown(0); _ = p.keyDown(14)
        let typed = p.keys[60].ui == 1 && p.keys[63].ui == 1
        _ = p.keyUp(0)
        p.releaseTyped()
        check(typed && p.keys[60].ui == 0 && p.keys[63].ui == 0, "typed keys play once each and all lift when the window loses focus")
        p.audition(1)
        for _ in 0..<60 { p.tick(0.01) }
        let rolled = chords[1].notes.allSatisfy { p.keys[$0].ui == 1 }
        for _ in 0..<320 { p.tick(0.01) }
        check(rolled && keyRange.allSatisfy { p.keys[$0].ui == 0 }, "an audition voicing rolls in and lets go")
        _ = pump(p, 60)

        p.press(50, 1); p.press(57, 1)
        _ = pump(p, 10)
        p.panic()
        _ = pump(p, 40)
        let quiet = pump(p, 10)
        check(quiet.peak < 1e-6 && keyRange.allSatisfy { p.keys[$0].ui == 0 }, String(format: "panic is silent (peak %.1e) and leaves no key held", quiet.peak))

        let running = p.snap
        p.stopAudio()
        check(wait(p) { p.audio == .off }, "audio switches off")
        bp_midi_inject(p.engine, 0x90, 60, 90)
        p.tick(0.016)
        check(p.audio == .off, "MIDI does not reopen audio that was switched off by hand")
        bp_midi_inject(p.engine, 0x80, 60, 64)
        p.press(62, 0.7)
        let again = wait(p) { p.audio == .on } && pump(p, 24, paced: true).peak > 0.02 // it is due 5 ms in
        p.release(62)
        check(again, "playing a key reopens it")
        p.stopAudio()
        _ = wait(p) { p.audio == .off } // which waits for the counters

        var s = BpRunStats()
        bp_run_stats(p.engine, &s)
        check(running.allocs_counted && running.allocs == 0 && s.dsp_mallocs == 0 && s.heap_allocs == 0 && s.buffer_copies == 0 && s.io_mallocs == 0,
              "0 allocs on the DSP and IO threads (malloc \(s.dsp_mallocs)/\(s.io_mallocs), heap \(s.heap_allocs), copies \(s.buffer_copies))")
        check(s.created == s.destroyed && s.created > 14 && s.destroy_errors == 0 && s.unreleased == 0 && s.errors == 0,
              "\(s.created) engines built, \(s.destroyed) released, 0 faults")
        p.shutdown()

        let keyed = Piano()
        _ = bp_use_sim(keyed.engine, 48000, 128)
        keyed.tick(0)
        bp_midi_inject(keyed.engine, 0x90, 60, 100)
        let opened = wait(keyed) { keyed.audio == .on }
        check(opened && pump(keyed, 40, paced: true).peak > 0.02, "a MIDI note opens audio from Ready and is heard")
        keyed.shutdown()

        if silent {
            let q = Piano()
            q.startAudio()
            q.press(60, 0.8)
            for _ in 0..<20 { q.tick(0.016); usleep(2000) }
            check(q.audio == .silent && q.keys[60].down, "BLOOD_SOUND_SILENT=1 never opens an output; keys still move")
            q.release(60)
            q.shutdown()
        }
    }
}

/// Lays the real window out off screen and draws it into a 2x bitmap.
func drawPreview(to path: String, size: NSSize, all: Bool, fit: Bool, ready: Bool) -> Int32 {
    _ = NSApplication.shared
    let piano = Piano()
    defer { piano.shutdown() }
    let deck = Deck(piano)
    let window = AppDelegate.makeWindow(deck, piano)
    window.setContentSize(size)
    if !ready {
        _ = bp_use_sim(piano.engine, 48000, 128)
        piano.startAudio()
        let end = CACurrentMediaTime() + 5
        while piano.audio != .on && CACurrentMediaTime() < end { piano.tick(0.004); usleep(4000) }
        var peak: Float = 0
        func run(_ blocks: UInt32) {
            for _ in 0..<blocks / 6 { _ = bp_sim_pump(piano.engine, 6, true, &peak, nil); piano.tick(0.016) }
        }
        piano.pedal(Int(BP_SUSTAIN), 1)
        for n in [38, 45] { piano.press(n, 0.6) }
        run(48)
        for n in [38, 45] { piano.release(n) }
        for (i, n) in [53, 60, 64, 67].enumerated() { piano.press(n, 0.45 + 0.15 * Float(i)) }
        piano.set(knob: K.lid, to: 0.72)
        run(60)
    }
    if all { deck.setShowsAll(true) }
    if fit { deck.toggleFit() }
    deck.sync()
    deck.layoutSubtreeIfNeeded()
    deck.tick(1)
    guard let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: Int(size.width * 2), pixelsHigh: Int(size.height * 2),
                                     bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                                     colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0) else { return 1 }
    rep.size = size
    deck.cacheDisplay(in: deck.bounds, to: rep)
    guard let png = rep.representation(using: .png, properties: [:]) else { return 1 }
    do { try png.write(to: URL(fileURLWithPath: path)) } catch { print("BloodPiano: \(error.localizedDescription)"); return 1 }
    print("preview: \(path)")
    return 0
}