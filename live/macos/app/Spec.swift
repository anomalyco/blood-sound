// Spec.swift: the instruments, presets, rooms, and knobs, in engine index order.
import Foundation

struct Instrument {
    let key: String
    let name: String
    let line: String
    var electric = false
}

let instruments = [
    Instrument(key: "jazz_grand", name: "Jazz Grand", line: "7-foot studio grand"),
    Instrument(key: "felt_upright", name: "Felt Upright", line: "Close home upright"),
    Instrument(key: "modal_grand", name: "Modal Grand", line: "9-foot concert grand"),
    Instrument(key: "waveguide_grand", name: "Waveguide", line: "Traveling waves"),
    Instrument(key: "rhodes_mk1", name: "Rhodes Mk I", line: "Struck tines, 1977", electric: true),
    Instrument(key: "wurlitzer_200", name: "Wurlitzer 200", line: "Steel reeds, 1970s", electric: true),
    Instrument(key: "close_grand", name: "Close Grand", line: "7-foot, above strings"),
]

let rooms: [(key: String, name: String)] = [
    ("dry", "Dry"), ("builtin", "Built-in"), ("maida_vale", "Maida Vale 5"),
    ("st_margarets", "St. Margaret’s"), ("guildhall", "Guildhall"), ("heslington", "Heslington"),
    ("york_minster", "York Minster"), ("lady_chapel", "Lady Chapel"),
    ("dixon_studio", "Dixon Studio"), ("hamilton_mausoleum", "Hamilton Mausoleum"),
]
let dryRoom = 0, builtInRoom = 1
let measuredRoomMix: Float = 0.18 // the engine's own send level for a measured room

/// Knob indices match `PhysKnobs` field order.
enum K {
    static let hammer = 0, felt = 1, lid = 2, body = 3, unison = 4, inharmonicity = 5, length = 6, wear = 7
    static let action = 8, sympathetic = 9, width = 10, roomMix = 11, drive = 12, tremolo = 13, rate = 14, tuning = 15
    static let count = 16
}

struct Preset {
    let key: String
    let name: String
    let knobs: [Float]

    /// Starts from `PhysKnobs.nominal()` and changes only the named fields, as the engine does.
    init(_ key: String, _ name: String, _ changes: [Int: Float] = [:]) {
        self.key = key
        self.name = name
        var k: [Float] = [0.5, 0.0, 1.0, 0.5, 0.5, 1.0, 1.0, 0.0, 0.5, 0.5, 1.0, 0.0, 0.0, 0.0, 4.2, 440.0]
        for (i, v) in changes { k[i] = v }
        knobs = k
    }
}

let presets = [
    Preset("nominal", "Nominal"),
    Preset("jazz_club", "Jazz Club", [K.roomMix: 0.13, K.sympathetic: 0.60, K.action: 0.60]),
    Preset("concert", "Concert", [K.roomMix: 0.16, K.sympathetic: 0.65, K.width: 1.05]),
    Preset("felt_intimate", "Felt Intimate", [
        K.hammer: 0.32, K.felt: 0.78, K.lid: 0.55, K.body: 0.70, K.unison: 0.62, K.action: 0.72,
        K.sympathetic: 0.55, K.width: 1.15, K.roomMix: 0.16,
    ]),
    Preset("felt_midnight", "Felt Midnight", [
        K.hammer: 0.18, K.felt: 0.96, K.lid: 0.35, K.body: 0.80, K.unison: 0.68, K.wear: 0.25, K.action: 0.85,
        K.sympathetic: 0.60, K.width: 1.25, K.roomMix: 0.24,
    ]),
    Preset("giant_20ft", "Giant 20 ft", [
        K.hammer: 0.48, K.lid: 1.0, K.body: 0.85, K.unison: 0.38, K.inharmonicity: 0.14, K.length: 2.6,
        K.action: 0.55, K.sympathetic: 0.90, K.width: 1.25, K.roomMix: 0.28,
    ]),
    Preset("suitcase", "Suitcase", [
        K.drive: 0.22, K.tremolo: 0.42, K.rate: 3.6, K.width: 1.15, K.roomMix: 0.14,
    ]),
    Preset("jazz_rhodes", "Jazz Rhodes", [
        K.hammer: 0.42, K.lid: 0.90, K.drive: 0.14, K.tremolo: 0.20, K.rate: 4.4, K.width: 1.0, K.roomMix: 0.16,
    ]),
    Preset("wurli_vibrato", "Wurli Vibrato", [
        K.drive: 0.28, K.tremolo: 0.36, K.rate: 5.4, K.width: 0.9, K.roomMix: 0.12,
    ]),
]
let firstElectricPreset = 6

enum Taper {
    case linear
    case log
    /// Half of the travel on each side of `mid`, finest at the center.
    case around(Float)
}

struct KnobSpec {
    let key: String
    let name: String
    /// Used where the full name would not fit.
    var brief: String?
    let lo: Float
    let hi: Float
    var taper = Taper.linear
    var unit = ""
    var digits = 2
    let hint: String

    func fraction(_ v: Float) -> Float {
        let x = min(max(v, lo), hi)
        switch taper {
        case .linear: return (x - lo) / (hi - lo)
        case .log: return logf(x / lo) / logf(hi / lo)
        case .around(let mid):
            let t = x < mid ? -powf((mid - x) / (mid - lo), 0.5) : powf((x - mid) / (hi - mid), 0.5)
            return 0.5 + 0.5 * t
        }
    }

    func value(_ f: Float) -> Float {
        let t = min(max(f, 0), 1)
        switch taper {
        case .linear: return lo + t * (hi - lo)
        case .log: return lo * powf(hi / lo, t)
        case .around(let mid):
            let u = 2 * t - 1
            return u < 0 ? mid - u * u * (mid - lo) : mid + u * u * (hi - mid)
        }
    }

    func show(_ v: Float) -> String {
        let s = String(format: "%.\(digits)f", abs(v))
        let minus = v < 0 && Float(s) != 0 ? "\u{2212}" : ""
        return minus + s + unit
    }
}

let knobSpecs: [KnobSpec] = [
    KnobSpec(key: "hammer_hardness", name: "Hammer", lo: 0, hi: 1, hint: "How hard the hammers are"),
    KnobSpec(key: "felt", name: "Felt", lo: 0, hi: 1, hint: "Felt strip between hammers and strings"),
    KnobSpec(key: "lid", name: "Lid", lo: 0, hi: 1, hint: "Closed to fully open"),
    KnobSpec(key: "body", name: "Body", lo: 0, hi: 1, hint: "Weight of the soundboard"),
    KnobSpec(key: "unison_detune", name: "Unison", lo: 0, hi: 1.2, hint: "Detune between the strings of one note"),
    KnobSpec(key: "inharmonicity", name: "Stiffness", lo: 0, hi: 3, unit: "×", hint: "String stiffness, which stretches the overtones"),
    KnobSpec(key: "string_length", name: "Length", lo: 0.3, hi: 4, taper: .log, unit: "×", hint: "String length"),
    KnobSpec(key: "age_wear", name: "Wear", lo: 0, hi: 1, hint: "Years since the last tuning"),
    KnobSpec(key: "mech_noise", name: "Action", lo: 0, hi: 1, hint: "Key, damper and pedal noise"),
    KnobSpec(key: "sympathetic", name: "Sympathetic", brief: "Symp.", lo: 0, hi: 1.2, hint: "Resonance of the undamped strings"),
    KnobSpec(key: "stereo_width", name: "Width", lo: 0, hi: 1.5, hint: "Stereo width"),
    KnobSpec(key: "room_mix", name: "Room Mix", lo: 0, hi: 0.85, hint: "Level of the room"),
    KnobSpec(key: "drive", name: "Drive", lo: 0, hi: 1, hint: "Preamp drive"),
    KnobSpec(key: "tremolo_depth", name: "Tremolo", lo: 0, hi: 1, hint: "Tremolo depth"),
    KnobSpec(key: "tremolo_hz", name: "Rate", lo: 0.2, hi: 14, taper: .log, unit: " Hz", digits: 1, hint: "Tremolo rate"),
    KnobSpec(key: "tuning_hz", name: "Tuning", lo: 300, hi: 600, taper: .around(440), unit: " Hz", digits: 1, hint: "Pitch of A4"),
]
let gainSpec = KnobSpec(key: "gain", name: "Gain", lo: -60, hi: 12, taper: .around(0), unit: " dB", digits: 1, hint: "Master gain")

let heroKnobs = [K.hammer, K.felt, K.lid, K.body, K.sympathetic, K.roomMix]
let knobGroups: [(name: String, knobs: [Int])] = [
    ("Hammer & Action", [K.hammer, K.felt, K.action, K.wear]),
    ("Strings & Body", [K.length, K.inharmonicity, K.unison, K.body]),
    ("Resonance & Space", [K.lid, K.sympathetic, K.width, K.roomMix]),
    ("Color & Tuning", [K.drive, K.tremolo, K.rate, K.tuning]),
]

/// Knobs with no part to act on: grands have no tremolo, tines and reeds have no unison strings.
/// `--selftest` renders every pair and fails if this list is wrong.
func isInert(_ knob: Int, on model: Int) -> Bool {
    instruments[model].electric
        ? knob == K.unison || knob == K.sympathetic
        : knob == K.tremolo || knob == K.rate
}

let touches: [(name: String, gamma: Float)] = [("Soft", 0.65), ("Normal", 1.0), ("Hard", 1.5)]

let chords: [(name: String, notes: [Int])] = [
    ("Fmaj9", [41, 48, 57, 64, 67]),
    ("C♯m9", [37, 44, 52, 59, 63, 68]),
    ("Dm11", [38, 45, 53, 60, 64, 67]),
]

let keyRange = 21...108
func isBlack(_ note: Int) -> Bool { [1, 3, 6, 8, 10].contains(note % 12) }
func octaveName(_ note: Int) -> String { "C\(note / 12 - 1)" }