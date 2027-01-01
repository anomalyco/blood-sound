// main.swift: command-line switches, then the app.
import AppKit

setvbuf(stdout, nil, _IOLBF, 0)
let arguments = CommandLine.arguments
let silent = ProcessInfo.processInfo.environment["BLOOD_SOUND_SILENT"] == "1"

if arguments.contains("--help") {
    print("""
    usage: BloodPiano [--selftest | --preview <out.png> [width height] [--all] [--fit] [--ready]] [--require-audio]
      --selftest        verify the engine, controller, and presets without a window or CoreAudio
      --preview         draw the window to a PNG without showing it or playing anything
        --all           with all 16 knobs open
        --fit           with all 88 keys in view
        --ready         as it opens, before any note
      --require-audio   exit 2 instead of opening when BLOOD_SOUND_SILENT=1
    """)
    exit(0)
}
if arguments.contains("--selftest") {
    setenv("BLOOD_SOUND_SILENT", "1", 1)
    exit(SelfTest().run())
}
if let i = arguments.firstIndex(of: "--preview") {
    guard arguments.count > i + 1 else {
        FileHandle.standardError.write(Data("BloodPiano: --preview needs an output path\n".utf8))
        exit(2)
    }
    let dimensions = arguments.dropFirst(i + 2).prefix { !$0.hasPrefix("--") }
    let size = dimensions.compactMap(Double.init).filter { $0 >= 1 && $0 <= 8192 }
    guard dimensions.isEmpty || (dimensions.count == 2 && size.count == 2) else {
        FileHandle.standardError.write(Data("BloodPiano: --preview takes a width and a height from 1 to 8192\n".utf8))
        exit(2)
    }
    exit(drawPreview(to: arguments[i + 1], size: size.count == 2 ? NSSize(width: size[0], height: size[1]) : NSSize(width: 980, height: 520),
                     all: arguments.contains("--all"), fit: arguments.contains("--fit"), ready: arguments.contains("--ready")))
}
if silent && arguments.contains("--require-audio") {
    FileHandle.standardError.write(Data("BloodPiano: audio is required but BLOOD_SOUND_SILENT=1 is set\n".utf8))
    exit(2)
}

let app = NSApplication.shared
let delegate = AppDelegate()
app.setActivationPolicy(.regular)
app.delegate = delegate
app.run()