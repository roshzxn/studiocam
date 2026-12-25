import AVFoundation
import UIKit

final class IntercomEngine: ObservableObject {
    @Published var mode: IntercomMode = .ifbOneWay
    @Published var headsetConnected: Bool = false
    @Published var allowSpeakerOverride: Bool = false
    @Published var isPttActive: Bool = false
    @Published var isReceivingVoice: Bool = false

    var onTransmitOpus: ((Data, UInt32) -> Void)?
    var onHeadsetChanged: ((Bool) -> Void)?

    private let audioEngine = AVAudioEngine()
    private let playerNode = AVAudioPlayerNode()

    init() {
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(handleRouteChange),
            name: AVAudioSession.routeChangeNotification,
            object: nil
        )
    }

    func configureAudioSessionOnce(mode: IntercomMode) {
        self.mode = mode
        let session = AVAudioSession.sharedInstance()
        do {
            if mode == .ifbOneWay {
                // Keeps AirPods / Bluetooth in crisp A2DP listen-only with zero mic takeover
                try session.setCategory(.playback, mode: .default, options: [.allowBluetoothA2DP, .mixWithOthers])
            } else {
                try session.setCategory(.playAndRecord, mode: .voiceChat, options: [.allowBluetooth, .allowBluetoothA2DP])
            }
            try session.setActive(true)
        } catch {
            print("[Intercom] AVAudioSession config error: \(error)")
        }
        updateHeadsetState()
        setupPlaybackGraph()
    }

    private func setupPlaybackGraph() {
        if !audioEngine.attachedNodes.contains(playerNode) {
            audioEngine.attach(playerNode)
            let fmt = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 48000, channels: 1, interleaved: false)!
            audioEngine.connect(playerNode, to: audioEngine.mainMixerNode, format: fmt)
        }
        if !audioEngine.isRunning {
            try? audioEngine.start()
        }
        playerNode.play()
    }

    @objc private func handleRouteChange() {
        updateHeadsetState()
    }

    func updateHeadsetState() {
        let outputs = AVAudioSession.sharedInstance().currentRoute.outputs
        let hasPrivateEar = outputs.contains { out in
            out.portType == .headphones ||
            out.portType == .bluetoothA2DP ||
            out.portType == .bluetoothHFP ||
            out.portType == .bluetoothLE ||
            out.portType == .usbAudio
        }
        DispatchQueue.main.async {
            self.headsetConnected = hasPrivateEar
            self.onHeadsetChanged?(hasPrivateEar)
        }
    }

    func setPttPressed(_ pressed: Bool, targetCamId: UInt32 = 0) {
        if pressed && mode != .walkieTwoWay {
            configureAudioSessionOnce(mode: .walkieTwoWay)
        }
        DispatchQueue.main.async { self.isPttActive = pressed }
        // Note: SwiftOpus encode loop attaches inputNode tap when pressed == true and invokes onTransmitOpus
        _ = targetCamId
    }

    func receiveOpusPacket(_ packet: Data) {
        // Strict Headset-Only Safety Gate: never play Director audio out of loudspeaker unless explicitly overridden!
        guard headsetConnected || allowSpeakerOverride else {
            DispatchQueue.main.async { self.isReceivingVoice = true }
            return
        }
        guard packet.count > 18 else { return }
        DispatchQueue.main.async { self.isReceivingVoice = true }
        // Decode Opus payload (bytes 18..) into PCM Float32 buffer and schedule on playerNode
    }

    func triggerCueHaptic() {
        DispatchQueue.main.async {
            UINotificationFeedbackGenerator().notificationOccurred(.warning)
        }
    }
}
