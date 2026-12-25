import Foundation

enum TallyState: String, Codable {
    case program
    case preview
    case standby
}

enum IntercomMode: String, Codable, CaseIterable {
    case ifbOneWay = "ifb_one_way"
    case walkieTwoWay = "walkie_two_way"
}

enum CameraLensKind: String, Codable, CaseIterable, Identifiable {
    case ultraWide = "ultra_wide"
    case wide = "wide"
    case telephoto = "telephoto"
    case front = "front"

    var id: String { rawValue }
    var displayLabel: String {
        switch self {
        case .ultraWide: return "0.5x"
        case .wide: return "1x"
        case .telephoto: return "2x+"
        case .front: return "Front"
        }
    }
}

struct TallyPayload: Codable {
    let type: String
    let sourceName: String?
    let state: TallyState
    let inProgram: Bool
    let inPreview: Bool
    let inTransition: Bool?
    let programScene: String?
    let previewScene: String?
    let onAir: OnAirInfo?
}

struct OnAirInfo: Codable {
    let streaming: Bool
    let recording: Bool
}

struct DirectorCuePayload: Codable {
    let type: String
    let targetDeviceId: String?
    let from: String?
    let cue: String?
    let pttActive: Bool?
    let durationMs: Int?
}

struct RosterCamera: Codable, Identifiable {
    let camId: Int
    let deviceId: String
    let name: String
    let sourceName: String
    let os: String
    let transport: String
    let batteryPct: Int
    let thermal: String
    let headsetConnected: Bool
    let videoPaused: Bool?
    let intercomMode: String
    let tally: TallyState
    let lastAck: String?
    let lenses: [String]?

    var id: String { deviceId }
}

struct CustomSceneSlot: Codable, Identifiable {
    let label: String
    let scene: String
    let mode: String
    var id: String { "\(label)-\(scene)" }
}

struct RosterSyncPayload: Codable {
    let type: String
    let programScene: String
    let previewScene: String
    let studioMode: Bool
    let streaming: Bool
    let recording: Bool
    let allowMobileSceneSwitch: Bool?
    let customScenes: [CustomSceneSlot]?
    let scenes: [String]
    let cameras: [RosterCamera]
}

struct CamSetCommand: Codable {
    let type: String
    let targetDeviceId: String?
    let lens: String?
    let iso: Double?
    let shutterNs: Double?
    let wbKelvin: Double?
    let focusMode: String?
    let focusDist: Double?
    let zoom: Double?
}
