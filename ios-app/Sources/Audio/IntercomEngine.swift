import AVFoundation
import UIKit

struct IntercomDedup {
    private var order: [UInt64] = []
    private var seen: Set<UInt64> = []
    private let maxEntries: Int

    init(maxEntries: Int = 128) {
        self.maxEntries = maxEntries
    }

    /// Returns true if this `(srcCamId, seq)` packet has not been played recently (#10).
    mutating func accept(packet: Data) -> Bool {
        guard packet.count > 18 else { return false }
        let srcId = (UInt32(packet[4]) << 24) |
            (UInt32(packet[5]) << 16) |
            (UInt32(packet[6]) << 8) |
            UInt32(packet[7])
        let seq = (UInt32(packet[12]) << 24) |
            (UInt32(packet[13]) << 16) |
            (UInt32(packet[14]) << 8) |
            UInt32(packet[15])
        let key = (UInt64(srcId) << 32) | UInt64(seq)
        if seen.contains(key) { return false }
        seen.insert(key)
        order.append(key)
        if order.count > maxEntries {
            let evicted = order.removeFirst()
            seen.remove(evicted)
        }
        return true
    }
}

final class IntercomEngine: ObservableObject {
    @Published var mode: IntercomMode = .ifbOneWay
    @Published var headsetConnected: Bool = false
    @Published var allowSpeakerOverride: Bool = false {
        didSet {
            stateLock.lock()
            speakerOverrideCache = allowSpeakerOverride
            stateLock.unlock()
        }
    }
    @Published var isPttActive: Bool = false
    @Published var isReceivingVoice: Bool = false

    var onTransmitPcm: ((Data, UInt32) -> Void)?
    var onHeadsetChanged: ((Bool) -> Void)?

    private let audioQueue = DispatchQueue(label: "studiocam.intercom.audio")
    private let audioEngine = AVAudioEngine()
    private let playerNode = AVAudioPlayerNode()
    private let playFormat = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 48000, channels: 1, interleaved: false)!
    private let stateLock = NSLock()
    private var tapInstalled = false
    private var sessionMode: IntercomMode = .ifbOneWay
    private var pttPressedFlag = false
    private var pttTargetCamId: UInt32 = 0
    private var headsetConnectedCache = false
    private var speakerOverrideCache = false
    private var dedup = IntercomDedup()

    init() {
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(handleRouteChange),
            name: AVAudioSession.routeChangeNotification,
            object: nil
        )
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(handleAudioInterruption(_:)),
            name: AVAudioSession.interruptionNotification,
            object: nil
        )
    }

    deinit {
        NotificationCenter.default.removeObserver(self)
    }

    static func isHeadsetRouteConnected() -> Bool {
        let outputs = AVAudioSession.sharedInstance().currentRoute.outputs
        return outputs.contains { out in
            out.portType == .headphones ||
            out.portType == .bluetoothA2DP ||
            out.portType == .bluetoothHFP ||
            out.portType == .bluetoothLE ||
            out.portType == .usbAudio
        }
    }

    func configureAudioSessionOnce(mode: IntercomMode) {
        audioQueue.async { [weak self] in
            self?.configureAudioSessionOnQueue(mode: mode)
        }
    }

    private func configureAudioSessionOnQueue(mode: IntercomMode) {
        let categoryChanged = (sessionMode != mode)
        sessionMode = mode
        DispatchQueue.main.async {
            self.mode = mode
        }

        if categoryChanged {
            removeMicTapOnQueue()
            if audioEngine.isRunning {
                playerNode.stop()
                audioEngine.stop()
            }
            audioEngine.reset()
        }

        let session = AVAudioSession.sharedInstance()
        do {
            if mode == .ifbOneWay {
                // Keeps AirPods / Bluetooth in crisp A2DP listen-only with zero mic takeover
                try session.setCategory(.playback, mode: .default, options: [.allowBluetoothA2DP, .mixWithOthers])
            } else {
                try session.setCategory(.playAndRecord, mode: .voiceChat, options: [.allowBluetooth, .allowBluetoothA2DP])
            }
            try? session.setPreferredSampleRate(48000)
            try session.setActive(true)
        } catch {
            print("[Intercom] AVAudioSession config error: \(error)")
        }

        updateHeadsetStateOnQueue()
        setupPlaybackGraphOnQueue()
    }

    private func setupPlaybackGraphOnQueue() {
        if !audioEngine.attachedNodes.contains(playerNode) {
            audioEngine.attach(playerNode)
        }
        if audioEngine.outputConnectionPoints(for: playerNode, outputBus: 0).isEmpty {
            audioEngine.connect(playerNode, to: audioEngine.mainMixerNode, format: playFormat)
        }
        if !audioEngine.isRunning {
            try? audioEngine.start()
        }
        guard audioEngine.isRunning else { return }
        if !playerNode.isPlaying {
            playerNode.play()
        }
    }

    private func removeMicTapOnQueue() {
        guard tapInstalled else { return }
        audioEngine.inputNode.removeTap(onBus: 0)
        tapInstalled = false
    }

    @objc private func handleRouteChange() {
        audioQueue.async { [weak self] in
            self?.updateHeadsetStateOnQueue()
        }
    }

    @objc private func handleAudioInterruption(_ notification: Notification) {
        guard let info = notification.userInfo,
              let rawType = info[AVAudioSessionInterruptionTypeKey] as? UInt,
              let type = AVAudioSession.InterruptionType(rawValue: rawType) else { return }

        audioQueue.async { [weak self] in
            guard let self = self else { return }
            switch type {
            case .began:
                self.removeMicTapOnQueue()
                if self.audioEngine.isRunning {
                    self.playerNode.stop()
                    self.audioEngine.stop()
                }
            case .ended:
                self.configureAudioSessionOnQueue(mode: self.sessionMode)
            @unknown default:
                break
            }
        }
    }

    func updateHeadsetState() {
        audioQueue.async { [weak self] in
            self?.updateHeadsetStateOnQueue()
        }
    }

    private func updateHeadsetStateOnQueue() {
        let hasPrivateEar = Self.isHeadsetRouteConnected()
        stateLock.lock()
        headsetConnectedCache = hasPrivateEar
        stateLock.unlock()

        DispatchQueue.main.async {
            self.headsetConnected = hasPrivateEar
            self.onHeadsetChanged?(hasPrivateEar)
        }
    }

    private func setPttStateCache(active: Bool, targetCamId: UInt32) {
        stateLock.lock()
        pttPressedFlag = active
        pttTargetCamId = targetCamId
        stateLock.unlock()
    }

    private func readTapTransmitState() -> (active: Bool, targetCamId: UInt32) {
        stateLock.lock()
        let result = (pttPressedFlag, pttTargetCamId)
        stateLock.unlock()
        return result
    }

    private func canPlayIncomingVoice() -> Bool {
        stateLock.lock()
        let allowed = headsetConnectedCache || speakerOverrideCache
        stateLock.unlock()
        return allowed
    }

    func setPttPressed(_ pressed: Bool, targetCamId: UInt32 = 0) {
        audioQueue.async { [weak self] in
            guard let self = self else { return }
            self.setPttStateCache(active: pressed, targetCamId: targetCamId)

            guard pressed else {
                self.removeMicTapOnQueue()
                DispatchQueue.main.async { self.isPttActive = false }
                return
            }

            let session = AVAudioSession.sharedInstance()
            switch session.recordPermission {
            case .granted:
                self.activateWalkieTapOnQueue()
            case .undetermined:
                session.requestRecordPermission { [weak self] granted in
                    self?.audioQueue.async { [weak self] in
                        guard let self = self else { return }
                        let (stillPressed, _) = self.readTapTransmitState()
                        if granted && stillPressed {
                            self.activateWalkieTapOnQueue()
                        } else {
                            self.setPttStateCache(active: false, targetCamId: targetCamId)
                            DispatchQueue.main.async { self.isPttActive = false }
                        }
                    }
                }
            case .denied:
                print("[Intercom] Microphone permission denied; Walkie-Talkie PTT blocked.")
                self.setPttStateCache(active: false, targetCamId: targetCamId)
                DispatchQueue.main.async { self.isPttActive = false }
            @unknown default:
                self.setPttStateCache(active: false, targetCamId: targetCamId)
                DispatchQueue.main.async { self.isPttActive = false }
            }
        }
    }

    private func activateWalkieTapOnQueue() {
        if sessionMode != .walkieTwoWay {
            configureAudioSessionOnQueue(mode: .walkieTwoWay)
        }
        guard !tapInstalled else {
            DispatchQueue.main.async { self.isPttActive = true }
            return
        }

        let input = audioEngine.inputNode
        let hwFmt = input.outputFormat(forBus: 0)
        guard hwFmt.sampleRate > 0, hwFmt.channelCount > 0 else {
            print("[Intercom] Invalid microphone hardware format: \(hwFmt)")
            setPttStateCache(active: false, targetCamId: pttTargetCamId)
            DispatchQueue.main.async { self.isPttActive = false }
            return
        }

        let converter = AVAudioConverter(from: hwFmt, to: playFormat)
        let targetFormat = playFormat
        input.installTap(onBus: 0, bufferSize: 960, format: hwFmt) { [weak self] buf, _ in
            guard let self = self else { return }
            let state = self.readTapTransmitState()
            guard state.active else { return }

            let ratio = 48000.0 / max(8000.0, hwFmt.sampleRate)
            let targetFrames = AVAudioFrameCount(max(1, Int(ceil(Double(buf.frameLength) * ratio))))
            guard let outBuf = AVAudioPCMBuffer(pcmFormat: targetFormat, frameCapacity: targetFrames) else { return }

            if let conv = converter {
                var err: NSError?
                var fed = false
                conv.convert(to: outBuf, error: &err) { _, status in
                    if fed {
                        status.pointee = .noDataNow
                        return nil
                    }
                    fed = true
                    status.pointee = .haveData
                    return buf
                }
                if err != nil {
                    return
                }
            } else if abs(hwFmt.sampleRate - 48000.0) < 1.0,
                      let src = buf.floatChannelData?[0],
                      let dst = outBuf.floatChannelData?[0] {
                let count = Int(min(buf.frameLength, outBuf.frameCapacity))
                memcpy(dst, src, count * MemoryLayout<Float>.size)
                outBuf.frameLength = AVAudioFrameCount(count)
            } else {
                return
            }

            guard let floats = outBuf.floatChannelData?[0], outBuf.frameLength > 0 else { return }
            var pcm = Data(capacity: Int(outBuf.frameLength) * 2)
            for i in 0..<Int(outBuf.frameLength) {
                let clamped = max(-1.0, min(1.0, floats[i]))
                var s16 = Int16(clamped * 32767.0).littleEndian
                withUnsafeBytes(of: &s16) { pcm.append(contentsOf: $0) }
            }
            self.onTransmitPcm?(pcm, state.targetCamId)
        }
        tapInstalled = true
        if !audioEngine.isRunning {
            try? audioEngine.start()
        }
        if audioEngine.isRunning && !playerNode.isPlaying {
            playerNode.play()
        }
        DispatchQueue.main.async { self.isPttActive = true }
    }

    func receiveIntercomPacket(_ packet: Data) {
        guard packet.count > 18 else { return }
        let flags = packet[3]
        guard (flags & 0x08) != 0 else { return } // 48 kHz mono Int16 PCM payload

        stateLock.lock()
        let accepted = dedup.accept(packet: packet)
        stateLock.unlock()
        guard accepted else { return }

        // Strict Headset-Only Safety Gate: never play Director audio out of loudspeaker unless explicitly overridden
        guard canPlayIncomingVoice() else {
            DispatchQueue.main.async { self.isReceivingVoice = true }
            return
        }

        let pcmData = packet.subdata(in: 18..<packet.count)
        let sampleCount = pcmData.count / 2
        guard sampleCount > 0,
              let buf = AVAudioPCMBuffer(pcmFormat: playFormat, frameCapacity: AVAudioFrameCount(sampleCount)),
              let dst = buf.floatChannelData?[0] else { return }

        buf.frameLength = AVAudioFrameCount(sampleCount)
        pcmData.withUnsafeBytes { raw in
            let shorts = raw.bindMemory(to: Int16.self)
            for i in 0..<sampleCount {
                dst[i] = Float(Int16(littleEndian: shorts[i])) / 32768.0
            }
        }

        audioQueue.async { [weak self] in
            guard let self = self else { return }
            self.setupPlaybackGraphOnQueue()
            guard self.audioEngine.isRunning else { return }
            self.playerNode.scheduleBuffer(buf)
            DispatchQueue.main.async { self.isReceivingVoice = true }
        }
    }

    func triggerCueHaptic() {
        DispatchQueue.main.async {
            UINotificationFeedbackGenerator().notificationOccurred(.warning)
        }
    }
}
