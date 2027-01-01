// App.swift: window, menus, typing, and the 60 Hz timer.
import AppKit

final class PianoWindow: NSWindow {
    private static let shortcutKeys: NSEvent.ModifierFlags = [.command, .control, .option]
    weak var piano: Piano?
    override var canBecomeKey: Bool { true }

    override func keyDown(with event: NSEvent) {
        guard event.modifierFlags.intersection(Self.shortcutKeys).isEmpty else { return super.keyDown(with: event) }
        if event.isARepeat { return }
        if event.keyCode == 53 { piano?.panic(); return }
        if piano?.keyDown(event.keyCode) != true { super.keyDown(with: event) }
    }

    override func keyUp(with event: NSEvent) {
        if piano?.keyUp(event.keyCode) != true { super.keyUp(with: event) }
    }

    /// A key released while Command is down never reports keyUp, and a system shortcut on Control or
    /// Option can swallow it, so let go as any of them goes down.
    override func flagsChanged(with event: NSEvent) {
        if !event.modifierFlags.intersection(Self.shortcutKeys).isEmpty { piano?.releaseTyped() }
        super.flagsChanged(with: event)
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate, NSMenuDelegate, NSMenuItemValidation {
    let piano = Piano()
    private(set) lazy var deck = Deck(piano)
    private(set) var window: PianoWindow!
    private var timer: Timer?
    private var last = CACurrentMediaTime()
    private var activity: NSObjectProtocol?
    private var menuOpened: NSObjectProtocol?

    func applicationDidFinishLaunching(_ note: Notification) {
        piano.persists = true
        piano.restore()
        attach()
        window.setFrameAutosaveName("piano")
        if UserDefaults.standard.string(forKey: "NSWindow Frame piano") == nil { window.center() }
        NSApp.mainMenu = makeMenu()
        piano.onChange = { [unowned self] in changed() }
        if !bp_midi_open(piano.engine) { NSLog("Blood Piano: CoreMIDI is not available") }
        if piano.midiPick != 0 {
            bp_midi_select(piano.engine, piano.midiPick)
            var raw = [BpMidiSource](repeating: BpMidiSource(), count: 64)
            let count = Int(bp_midi_sources(&raw, 64))
            let found = raw.prefix(count).first { $0.uid == piano.midiPick }
            if let found { deck.setMidi(name: cString(found.name)) }
        }
        changed()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate()
        placeLights()

        let t = Timer(timeInterval: 1.0 / 60, repeats: true) { [unowned self] _ in tick() }
        t.tolerance = 0.002
        RunLoop.main.add(t, forMode: .common)
        timer = t
    }

    /// Makes the window and connects what calls back into the piano; `applicationWillTerminate` undoes it.
    func attach() {
        window = Self.makeWindow(deck, piano)
        window.delegate = self
        menuOpened = NotificationCenter.default.addObserver(forName: NSMenu.didBeginTrackingNotification, object: nil, queue: .main) { [weak self] _ in
            self?.piano.releaseTyped()
        }
    }

    static func makeWindow(_ deck: Deck, _ piano: Piano) -> PianoWindow {
        let w = PianoWindow(contentRect: NSRect(x: 0, y: 0, width: 980, height: 520),
                            styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView],
                            backing: .buffered, defer: true)
        w.piano = piano
        w.title = "Blood Piano"
        w.titleVisibility = .hidden
        w.titlebarAppearsTransparent = true
        w.titlebarSeparatorStyle = .none
        w.appearance = NSAppearance(named: .darkAqua)
        w.backgroundColor = Ink.bg
        w.isReleasedWhenClosed = false
        w.tabbingMode = .disallowed
        w.contentMinSize = NSSize(width: 780, height: 440)
        w.contentView = deck
        return w
    }

    private func tick() {
        let now = CACurrentMediaTime()
        let dt = min(now - last, 0.1)
        last = now
        if NSEvent.pressedMouseButtons & 1 == 0 { deck.letGo() }
        piano.tick(dt)
        if window.occlusionState.contains(.visible) { deck.tick(dt) }
    }

    private func changed() {
        deck.sync()
        let playing = piano.audio == .on || piano.audio == .starting
        if playing && activity == nil {
            activity = ProcessInfo.processInfo.beginActivity(options: [.userInitiatedAllowingIdleSystemSleep, .latencyCritical], reason: "Playing the piano")
        } else if !playing, let a = activity {
            ProcessInfo.processInfo.endActivity(a)
            activity = nil
        }
    }

    // MARK: Window

    /// Centers the traffic lights in the 46-point strip; AppKit resets them on every resize.
    private func placeLights() {
        guard !window.styleMask.contains(.fullScreen),
              let close = window.standardWindowButton(.closeButton),
              let bar = close.superview, let holder = bar.superview else { return }
        holder.frame = NSRect(x: 0, y: window.frame.height - Deck.strip, width: window.frame.width, height: Deck.strip)
        for (i, kind) in [NSWindow.ButtonType.closeButton, .miniaturizeButton, .zoomButton].enumerated() {
            guard let b = window.standardWindowButton(kind) else { continue }
            b.setFrameOrigin(NSPoint(x: 20 + CGFloat(i) * 21, y: (Deck.strip - b.frame.height) / 2))
        }
    }

    func windowDidResize(_ n: Notification) { placeLights() }
    func windowDidBecomeKey(_ n: Notification) { placeLights() }
    func windowDidExitFullScreen(_ n: Notification) { placeLights() }
    func windowDidResignKey(_ n: Notification) { deck.letGo(); piano.releaseTyped(); placeLights() }
    func applicationShouldTerminateAfterLastWindowClosed(_ app: NSApplication) -> Bool { true }
    func applicationSupportsSecureRestorableState(_ app: NSApplication) -> Bool { true }

    func applicationWillTerminate(_ n: Notification) {
        // AppKit still closes the window and its menus after this, so detach everything that would call back.
        timer?.invalidate()
        if let m = menuOpened { NotificationCenter.default.removeObserver(m) }
        menuOpened = nil
        window?.delegate = nil
        window?.piano = nil
        piano.onChange = {}
        piano.shutdown()
    }

    // MARK: Menus

    private func makeMenu() -> NSMenu {
        let main = NSMenu()
        func add(_ title: String, _ items: [NSMenuItem]) -> NSMenu {
            let menu = NSMenu(title: title)
            items.forEach(menu.addItem)
            let holder = NSMenuItem(title: title, action: nil, keyEquivalent: "")
            holder.submenu = menu
            main.addItem(holder)
            return menu
        }
        func item(_ t: String, _ a: Selector, _ k: String = "", _ mods: NSEvent.ModifierFlags = .command) -> NSMenuItem {
            let i = NSMenuItem(title: t, action: a, keyEquivalent: k)
            i.keyEquivalentModifierMask = mods
            return i
        }
        _ = add("Blood Piano", [
            item("About Blood Piano", #selector(NSApplication.orderFrontStandardAboutPanel(_:))), .separator(),
            item("Hide Blood Piano", #selector(NSApplication.hide(_:)), "h"),
            item("Hide Others", #selector(NSApplication.hideOtherApplications(_:)), "h", [.command, .option]),
            item("Show All", #selector(NSApplication.unhideAllApplications(_:))), .separator(),
            item("Quit Blood Piano", #selector(NSApplication.terminate(_:)), "q"),
        ])
        var pianos = instruments.enumerated().map { i, p -> NSMenuItem in
            let m = item(p.name, #selector(pickPiano(_:)), "\(i + 1)")
            m.tag = i
            return m
        }
        pianos.append(.separator())
        for (title, tag) in [("Preset", 1), ("Room", 2)] {
            let sub = NSMenu(title: title)
            sub.delegate = self
            let holder = NSMenuItem(title: title, action: nil, keyEquivalent: "")
            holder.tag = tag
            holder.submenu = sub
            pianos.append(holder)
        }
        _ = add("Piano", pianos)
        let voicings = NSMenu(title: "Audition")
        voicings.delegate = self
        let holder = NSMenuItem(title: "Audition", action: nil, keyEquivalent: "")
        holder.submenu = voicings
        _ = add("Play", [
            item("Audio On", #selector(toggleAudio), "\r"), item("Panic", #selector(stopEverything), "."), .separator(),
            holder, .separator(),
            item("Type to Play", #selector(toggleTyping), "k"),
            item("Octave Down", #selector(octaveDown), "["), item("Octave Up", #selector(octaveUp), "]"),
        ])
        _ = add("View", [
            item("Fit 88 Keys", #selector(toggleFit), "0"), item("Show All 16 Knobs", #selector(toggleDrawer), "d"), .separator(),
            item("Enter Full Screen", #selector(NSWindow.toggleFullScreen(_:)), "f", [.command, .control]),
        ])
        NSApp.windowsMenu = add("Window", [
            item("Minimize", #selector(NSWindow.performMiniaturize(_:)), "m"), item("Zoom", #selector(NSWindow.performZoom(_:))),
            item("Close", #selector(NSWindow.performClose(_:)), "w"),
        ])
        return main
    }

    func menuNeedsUpdate(_ menu: NSMenu) {
        menu.removeAllItems()
        let items = menu.title == "Preset" ? deck.presetItems() : (menu.title == "Room" ? deck.roomItems() : deck.chordItems())
        items.forEach(menu.addItem)
    }

    func validateMenuItem(_ i: NSMenuItem) -> Bool {
        switch i.action {
        case #selector(pickPiano(_:)): i.state = i.tag == piano.model ? .on : .off
        case #selector(toggleAudio):
            i.title = piano.audio == .on || piano.audio == .starting ? "Audio Off" : "Audio On"
            return piano.audio != .silent
        case #selector(toggleTyping): i.state = piano.typing ? .on : .off
        case #selector(toggleFit): i.state = deck.board.fitAll ? .on : .off
        case #selector(toggleDrawer): i.state = deck.showsAll ? .on : .off
        default: break
        }
        return true
    }

    @objc private func pickPiano(_ i: NSMenuItem) { piano.choose(model: i.tag) }
    @objc private func toggleAudio() { piano.toggleAudio() }
    @objc private func stopEverything() { piano.panic() }
    @objc private func toggleTyping() { piano.set(typing: !piano.typing) }
    @objc private func octaveDown() { shift(-1) }
    @objc private func octaveUp() { shift(1) }
    @objc private func toggleFit() { deck.toggleFit() }
    @objc private func toggleDrawer() { deck.setShowsAll(!deck.showsAll) }
    private func shift(_ by: Int) { piano.shiftOctave(by) }
}