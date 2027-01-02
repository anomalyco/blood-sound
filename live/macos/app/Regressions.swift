// Regressions.swift: self-tests for races and lifetimes. Each one reproduces a bug the app once had.
import AppKit

extension SelfTest {
    func regressions() {
        startAndStop()
        outputChanges()
        handoff()
        repeatedKeys()
        roomLevel()
        latches()
        auditions()
        controller()
        lifetimes()
    }

    /// A controller on simulated IO, still Ready.
    private func fresh() -> Piano {
        let p = Piano()
        _ = bp_use_sim(p.engine, 48000, 128)
        p.tick(0)
        return p
    }

    /// Plays in real time, ticking as often as the app does.
    private func play(_ p: Piano, _ seconds: Double) -> Float {
        var peak: Float = 0
        for _ in 0..<Int(seconds * 48000 / 128 / 6) { peak = max(peak, pump(p, 6, paced: true).peak) }
        return peak
    }

    /// Restarts the engine as a device change would, which lets go of nothing first, and returns how
    /// many strikes the old one was still holding.
    private func stillHeld(_ p: Piano) -> UInt32 {
        let before = p.snap.swaps
        p.choose(output: "", buffer: 128)
        guard wait(p, until: { p.snap.swaps != before && p.audio == .on }) else { return .max }
        var s = BpRunStats()
        bp_run_stats(p.engine, &s)
        return s.held
    }

    private func startAndStop() {
        let p = fresh()
        var stuck = 0
        for i in 0..<60 {
            p.startAudio()
            if i % 3 != 0 { usleep(UInt32.random(in: 0...(i % 3 == 1 ? 200 : 30_000))) }
            p.stopAudio()
            if !wait(p, 2, until: { p.audio == .off }) { stuck += 1 }
        }
        check(stuck == 0, "60 starts stopped at random moments all end Off")

        var lost = 0, unnoticed = 0
        for _ in 0..<60 {
            _ = bp_use_sim(p.engine, 1, 128) // no engine runs at 1 Hz
            p.startAudio()
            // The attempt fails within microseconds, finer than usleep can aim.
            let aim = CACurrentMediaTime() + Double.random(in: 0...0.0002)
            while CACurrentMediaTime() < aim {}
            _ = bp_use_sim(p.engine, 48000, 128)
            p.startAudio()
            if !wait(p, 2, until: { p.audio == .on }) { lost += 1 }
            p.stopAudio()
            _ = wait(p, 2) { p.audio == .off }
            _ = bp_use_sim(p.engine, 1, 128)
            p.startAudio()
            if !wait(p, 2, until: { p.audio == .failed && !p.problem.isEmpty }) { unnoticed += 1 }
        }
        check(lost == 0 && unnoticed == 0, "60 failing starts report it, and a start asked for meanwhile still happens")

        _ = bp_use_sim(p.engine, 48000, 128)
        var silent = 0
        for _ in 0..<10 {
            p.startAudio()
            _ = wait(p) { p.audio == .on }
            p.stopAudio()
            p.press(60, 0.8)
            if !wait(p, 2, until: { p.audio == .on }) || play(p, 0.1) < 0.02 { silent += 1 }
            p.release(60)
        }
        check(silent == 0, "a key struck while audio is closing reopens it and is heard")

        var wedged = 0
        for i in 0..<60 {
            p.stopAudio()
            _ = wait(p, 2) { p.audio == .off }
            p.startAudio()
            if i % 3 != 0 { usleep(UInt32.random(in: 0...(i % 3 == 1 ? 500 : 25_000))) }
            p.stopAudio()
            if i % 2 == 0 { usleep(UInt32.random(in: 0...400)) }
            p.startAudio()
            if !wait(p, 2, until: { p.audio == .on }) { wedged += 1 }
        }
        check(wedged == 0, "60 start-stop-start races all settle On")
        p.shutdown()
    }

    private func outputChanges() {
        let p = fresh()
        var lost = 0
        for i in 0..<40 {
            p.startAudio()
            usleep(UInt32.random(in: 0...30_000))
            if i % 2 == 0 { p.choose(output: "", buffer: 64) }
            p.choose(output: "", buffer: 256)
            if !wait(p, 2, until: { p.audio == .on && p.snap.buffer_frames == 256 }) { lost += 1 }
            p.stopAudio()
            _ = wait(p, 2) { p.audio == .off }
            p.choose(output: "", buffer: 128)
        }
        check(lost == 0, "40 buffer changes made while audio was starting all take effect")

        var skipped = 0
        for i in 0..<20 {
            let target: UInt32 = i % 2 == 0 ? 256 : 64
            p.startAudio()
            _ = wait(p, 2) { p.audio == .on }
            p.stopAudio()
            p.choose(output: "", buffer: Int(target))
            p.startAudio()
            if !wait(p, 2, until: { p.audio == .on && p.snap.buffer_frames == target }) { skipped += 1 }
        }
        check(skipped == 0, "20 stop-change-start sequences all apply the new buffer size")

        // Startup sustain snapshot must not outlive an immediate UI release before the first DSP block.
        let ped = fresh()
        ped.pedal(Int(BP_SUSTAIN), 1)
        ped.startAudio()
        let pedOn = wait(ped, 2) { ped.audio == .on }
        ped.pedal(Int(BP_SUSTAIN), 0)
        ped.press(72, 0.8)
        _ = play(ped, 0.08)
        ped.release(72)
        _ = play(ped, 0.35)
        let tail = pump(ped, 16, paced: true).peak
        check(pedOn && tail < 0.02, String(format: "a sustain pedal lifted right after open does not stick (tail %.4f)", tail))
        ped.shutdown()
        p.shutdown()
    }

    private func handoff() {
        var p = fresh()
        bp_midi_inject(p.engine, 0x90, 60, 100)
        bp_sim_at_handoff(p.engine, 0x80, 60, 64)
        _ = wait(p) { p.audio == .on }
        let tap = play(p, 0.5)
        check(tap > 0.02 && stillHeld(p) == 0, String(format: "a MIDI release that lands on the handoff follows its strike (peak %.3f)", tap))
        p.shutdown()

        p = fresh()
        bp_sim_at_handoff(p.engine, 0x90, 64, 100)
        p.startAudio()
        _ = wait(p) { p.audio == .on }
        let lone = play(p, 0.2)
        bp_midi_inject(p.engine, 0x80, 64, 64)
        _ = play(p, 0.1)
        check(lone > 0.02 && stillHeld(p) == 0, String(format: "a MIDI strike that lands on the handoff needs no later message to be heard (peak %.3f)", lone))
        p.shutdown()

        p = fresh()
        bp_midi_inject(p.engine, 0x90, 60, 100)
        bp_sim_at_handoff(p.engine, 0xB0, 120, 0)
        _ = wait(p) { p.audio == .on }
        let cut = play(p, 0.3)
        check(cut < 1e-6 && stillHeld(p) == 0, String(format: "All Sound Off on the handoff silences what was waiting (peak %.1e)", cut))
        p.shutdown()

        p = fresh()
        bp_midi_inject(p.engine, 0xB0, 64, 127)
        bp_sim_at_handoff(p.engine, 0xB0, 64, 0)
        p.startAudio()
        _ = wait(p) { p.audio == .on }
        p.press(60, 0.9)
        let struck = play(p, 0.15)
        p.release(60)
        _ = play(p, 0.8)
        let after = play(p, 0.1)
        check(struck > 0.02 && after < struck / 50, String(format: "a pedal lifted on the handoff is up in the engine too (peak %.3f to %.5f)", struck, after))
        p.shutdown()

        // Far more than can be replayed, then more than can even be queued.
        for pairs in [300, 700] {
            p = fresh()
            for i in 0..<pairs {
                bp_midi_inject(p.engine, 0x90, UInt8(40 + i % 40), 90)
                bp_midi_inject(p.engine, 0x80, UInt8(40 + i % 40), 64)
            }
            bp_midi_inject(p.engine, 0x90, 90, 90)
            _ = wait(p) { p.audio == .on }
            bp_midi_inject(p.engine, 0x80, 90, 64)
            _ = play(p, 0.6)
            check(stillHeld(p) == 0, "\(2 * pairs) MIDI events before audio opens leave nothing held")
            p.shutdown()
        }

        p = fresh()
        bp_sim_at_handoff(p.engine, 0xC0, 4, 0)
        p.startAudio()
        check(wait(p) { p.model == 4 && p.snap.swaps == 2 }, "a Program Change that lands on the handoff changes the engine, not just the label")
        p.shutdown()

        // The same handoff under fire: MIDI from another thread, keys from this one, 40 restarts.
        p = fresh()
        p.startAudio()
        let engine = p.engine
        let sent = DispatchGroup()
        DispatchQueue.global(qos: .userInteractive).async(group: sent) {
            for i in 0..<6000 {
                bp_midi_inject(engine, i % 2 == 0 ? 0x90 : 0x80, UInt8(30 + i / 2 % 50), 80)
                usleep(UInt32.random(in: 0...300))
            }
        }
        var restarts = 0
        while sent.wait(timeout: .now()) == .timedOut {
            p.press(84, 0.5)
            p.choose(output: "", buffer: 128)
            restarts += 1
            usleep(UInt32.random(in: 0...20_000))
            p.release(84)
            _ = pump(p, 8)
        }
        _ = wait(p) { p.audio == .on }
        _ = play(p, 0.6)
        let held = stillHeld(p)
        check(held == 0, "\(restarts) restarts during a stream of MIDI and typing leave nothing held (\(held))")
        p.shutdown()

        // Overfill pre[SRC_UI] past PRE_MAX (256) while MIDI arrives concurrently during open.
        let burst = fresh()
        for i in 0..<200 {
            let k = UInt8(48 + (i % 24))
            bp_note_on(burst.engine, k, 0.5)
            bp_note_off(burst.engine, k)
        }
        let done = DispatchSemaphore(value: 0)
        let eng = burst.engine
        burst.startAudio()
        DispatchQueue.global().async {
            for i in 0..<120 {
                // Explicit earlier host timestamp (1) so concurrent MIDI sorts ahead of every queued UI event.
                bp_midi_inject_at(eng, 1, 0xB0, 64, i % 2 == 0 ? 127 : 0)
                if i % 8 == 0 { usleep(50) }
            }
            bp_midi_inject_at(eng, 1, 0xB0, 64, 0)
            done.signal()
        }
        let burstOn = wait(burst, 3) { burst.audio == .on }
        done.wait()
        _ = play(burst, 0.25)
        let burstHeld = stillHeld(burst)
        check(burstOn && burstHeld == 0, "400 queued UI notes plus concurrent MIDI open cleanly without overflow or stuck notes")
        burst.shutdown()
    }

    /// Release and strike a key again before its first strike, delayed by the start, has played.
    private func repeatedKeys() {
        var worst: UInt32 = 0, quietest: Float = 1, short = 0
        for (presses, late) in [(2, false), (2, true), (3, false), (3, true), (2, false), (2, true)] {
            let p = fresh()
            p.press(60, 0.8)
            let deadline = CACurrentMediaTime() + 5
            while CACurrentMediaTime() < deadline {
                let st = bp_state(p.engine)
                if st == Int32(BP_ON) || st == Int32(BP_FAILED) { break }
                usleep(20)
            }
            // Before the first block, or after that strike was due but with no block played yet.
            if late { usleep(12_000) }
            for _ in 1..<presses { p.release(60); p.press(60, 0.8) }
            quietest = min(quietest, play(p, 0.8))
            if stillHeld(p) != 1 { short += 1 } // the last strike is still down
            p.release(60)
            p.press(60, 0.8)
            p.release(60)
            _ = play(p, 0.8)
            worst = max(worst, stillHeld(p))
            p.shutdown()
        }
        check(worst == 0 && short == 0 && quietest > 0.02, "a key struck again while audio opens is held once, then not at all")
    }

    private func roomLevel() {
        let p = fresh()
        p.choose(room: dryRoom)
        p.choose(preset: 0)
        p.startAudio()
        _ = wait(p) { p.audio == .on }
        /// What rings on in the room after a note has been damped.
        func tail() -> Double {
            p.panic()
            _ = pump(p, 4)
            p.press(60, 0.8)
            _ = pump(p, 40)
            p.release(60)
            _ = pump(p, 40)
            return pump(p, 80).rms
        }
        _ = tail()
        let before = p.snap.swaps
        p.choose(room: 5) // Heslington has the longest embedded IR buffer (1.60 s)
        _ = wait(p) { p.snap.swaps != before }
        _ = pump(p, 8)
        let shown = p.knobs[K.roomMix], heard = tail()
        p.set(knob: K.roomMix, to: 0)
        _ = pump(p, 40)
        let none = tail()
        p.set(knob: K.roomMix, to: measuredRoomMix)
        _ = pump(p, 40)
        let again = tail()
        check(shown == measuredRoomMix && heard > 5 * none && abs(heard / again - 1) < 0.1,
              String(format: "choosing a room from a dry preset is heard at the level shown (tail %.5f, set by hand %.5f, without %.5f)", heard, again, none))
        p.shutdown()
    }

    private func latches() {
        let p = fresh(), sustain = Int(BP_SUSTAIN), space: UInt16 = 49
        p.startAudio()
        _ = wait(p) { p.audio == .on }
        var ok = true
        for cc: UInt8 in [120, 123] {
            p.pedal(sustain, 1)
            p.latch(sustain, true)
            p.tick(0.016)
            ok = ok && p.latched[sustain]
            bp_midi_inject(p.engine, 0xB0, cc, 0)
            p.tick(0.016)
            ok = ok && !p.latched[sustain] && p.snap.pedal.2 == 0
            _ = p.keyDown(space)
            p.tick(0.016)
            ok = ok && p.snap.pedal.2 == 1
            _ = p.keyUp(space)
            p.tick(0.016)
            ok = ok && p.snap.pedal.2 == 0
        }
        check(ok, "MIDI All Notes Off unlatches the pedals, and Space lifts the sustain again")
        p.pedal(sustain, 0)
        p.latch(sustain, true)
        p.tick(0.016)
        let up = !p.latched[sustain]
        _ = p.keyDown(space)
        p.panic()
        p.pedal(sustain, 0.5)
        p.releaseTyped()
        p.tick(0.016)
        check(up && p.snap.pedal.2 == 0.5, "a pedal latched at 0 is up, and panic forgets that Space was down")
        p.shutdown()
    }

    private func auditions() {
        var p = fresh()
        p.startAudio()
        _ = wait(p) { p.audio == .on }
        func down() -> [Int] { keyRange.filter { p.keys[$0].ui > 0 } }
        p.audition(0)
        for _ in 0..<10 { p.tick(0.01) }
        p.audition(2)
        for _ in 0..<335 { p.tick(0.01) } // past the first one's end, not the second's
        let second = down() == chords[2].notes && keyRange.allSatisfy { p.keys[$0].ui < 2 }
        for _ in 0..<20 { p.tick(0.01) }
        check(second && down().isEmpty, "a second audition replaces the first and keeps its full length")
        p.shutdown()

        p = fresh()
        _ = bp_use_sim(p.engine, 1, 128)
        p.audition(0)
        let failed = wait(p) { p.audio == .failed }
        _ = bp_use_sim(p.engine, 48000, 128)
        p.startAudio()
        _ = wait(p) { p.audio == .on }
        for _ in 0..<60 { p.tick(0.01) }
        check(failed && down().isEmpty, "an audition whose audio failed to open does not play later")
        p.shutdown()
    }

    private func controller() {
        let p = fresh()
        p.restore(["gain": Double.nan, "knobs": [Double](repeating: .infinity, count: K.count), "octave": 5])
        let clean = p.gain == 0 && p.knobs == presets[1].knobs
        p.startAudio()
        check(clean && wait(p) { p.audio == .on }, "unreadable saved settings fall back to values that play")

        let deck = Deck(p)
        p.onChange = { [unowned deck] in deck.sync() }
        _ = p.keyDown(7)
        let moved = p.typeOctave == 6 && deck.board.capBase == p.typeBase
        p.set(typing: false)
        check(moved && deck.board.capBase == nil, "key caps follow the typing octave at once")
        p.onChange = {}

        let board = KeyboardView(p), strip = OverviewStrip(p, board)
        board.setFrameSize(NSSize(width: 500, height: 200))
        strip.setFrameSize(NSSize(width: 500, height: 25))
        board.scroll(to: 99)
        let whole = strip.frameRect.maxX
        board.setFrameSize(NSSize(width: 1000, height: 200))
        check(abs(whole - 500) < 0.01 && abs(strip.frameRect.maxX - 500) < 0.01, "the overview's frame stays on the strip when the window grows")
        p.shutdown()
    }

    private func lifetimes() {
        let before = bp_engine_count()
        weak var dropped: Piano?
        autoreleasepool {
            let p = fresh()
            dropped = p
            p.audition(0)
            _ = wait(p) { p.audio == .on }
            p.audition(1)
            _ = Deck(p)
        }
        check(dropped == nil && bp_engine_count() == before, "a piano dropped without shutdown closes its engine")

        let p = fresh()
        p.startAudio()
        _ = wait(p) { p.audio == .on }
        p.shutdown()
        p.shutdown()
        p.press(60, 0.8); p.release(60); p.pedal(2, 1); p.latch(2, true); p.audition(0); p.panic()
        p.choose(model: 1); p.choose(preset: 0); p.choose(room: 2); p.choose(touch: 2); p.choose(output: "", buffer: 64); p.choose(midi: 0)
        p.set(gain: 1); p.set(knob: 0, to: 1); p.toggleAudio(); p.stopAudio(); p.tick(0.016)
        check(p.engine == nil && p.audio == .off && bp_engine_count() == before, "shutdown can run twice, and a piano used after it stays silent")

        let app = AppDelegate()
        app.attach()
        _ = bp_use_sim(app.piano.engine, 48000, 128)
        app.piano.tick(0)
        let window = app.window!
        _ = app.piano.keyDown(0)
        for _ in 0..<2 { app.applicationWillTerminate(Notification(name: NSApplication.willTerminateNotification)) }
        NotificationCenter.default.post(name: NSMenu.didBeginTrackingNotification, object: nil)
        window.close()
        check(app.piano.engine == nil && window.delegate == nil && window.piano == nil && bp_engine_count() == before,
              "quitting detaches the window and menus before the engine goes")
    }
}
