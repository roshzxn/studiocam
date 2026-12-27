import Foundation
import Network
import UIKit
import Darwin

final class StudioCamTransport: ObservableObject {
    @Published var hubHost: String = UserDefaults.standard.string(forKey: "hubHost") ?? ""
    @Published var pairingPin: String = UserDefaults.standard.string(forKey: "pairingPin") ?? ""
    @Published var isControlConnected = false
    @Published var isMediaConnected = false
    @Published var isConnectionLost = false
    @Published var authErrorReason: String?
    @Published var discoveredHubs: [String: String] = [:]
    @Published var tallyState: TallyState = .standby
    @Published var programScene: String = ""
    @Published var previewScene: String = ""
    @Published var isOnAir: Bool = false
    @Published var activeCue: DirectorCuePayload?
    @Published var roster: RosterSyncPayload?

    var onControlMessage: ((Data) -> Void)?
    var onIntercomPacket: ((Data) -> Void)?
    var onMediaClientConnected: (() -> Void)?

    private var mediaListener: NWListener?
    private var mediaConn: NWConnection?
    private static let maxQueuedVideoBytes = 400_000
    private let videoLock = NSLock()
    private var queuedVideoBytes = 0
    private var skipUntilKeyframe = false
    private var controlConn: NWConnection?
    private var intercomUdp: NWConnection?
    private var intercomUdpListener: NWListener?
    private var discoveryFd: Int32 = -1
    private var discoveryActive = false
    // Random start, otherwise OBS drops our first packets after an app restart as duplicates
    private var seq = UInt32.random(in: 0...UInt32.max)
    private var myCamId: UInt32 = 1 // OBS assigns the real one in hello_ack
    private var deviceId: String = UIDevice.current.identifierForVendor?.uuidString ?? UUID().uuidString
    private var deviceName: String = UIDevice.current.name
    private var initialHeadsetConnected: Bool = false
    private let sendQueue = DispatchQueue(label: "studiocam.tx", qos: .userInteractive)
    private var rxControlBuf = Data()
    private var controlReadyOnSendQueue = false
    private var activeHostOnSendQueue = UserDefaults.standard.string(forKey: "hubHost") ?? ""
    private var activePinOnSendQueue = UserDefaults.standard.string(forKey: "pairingPin") ?? ""
    private var controlGeneration: UInt64 = 0
    private var hasEverConnectedControl = false
    private var lastControlRxDate = Date.distantPast
    private var heartbeatTimer: DispatchSourceTimer?

    func startServersAndConnect(deviceName: String, headsetConnected: Bool = false) {
        self.deviceName = deviceName
        self.initialHeadsetConnected = headsetConnected
        let host = hubHost.trimmingCharacters(in: .whitespacesAndNewlines)
        let pin = pairingPin.trimmingCharacters(in: .whitespacesAndNewlines)
        sendQueue.async { [weak self] in
            guard let self = self else { return }
            self.activeHostOnSendQueue = host
            self.activePinOnSendQueue = pin
            self.startHeartbeatTimerOnSendQueue()
            self.connectControl(host: host.isEmpty ? "127.0.0.1" : host, port: 47471)
        }
        startMediaTcpListener(port: 47470)
        startIntercomUdpListener(port: 47472)
        startDiscoveryListener()
    }

    func updateHubHost(_ host: String, pin: String? = nil) {
        let cleanHost = host.trimmingCharacters(in: .whitespacesAndNewlines)
        let cleanPin = (pin ?? pairingPin).trimmingCharacters(in: .whitespacesAndNewlines)
        hubHost = cleanHost
        pairingPin = cleanPin
        authErrorReason = nil
        UserDefaults.standard.set(cleanHost, forKey: "hubHost")
        UserDefaults.standard.set(cleanPin, forKey: "pairingPin")
        sendQueue.async { [weak self] in
            guard let self = self else { return }
            self.activeHostOnSendQueue = cleanHost
            self.activePinOnSendQueue = cleanPin
            self.controlReadyOnSendQueue = false
            self.controlGeneration &+= 1
            self.controlConn?.cancel()
            self.controlConn = nil
            self.connectControl(host: cleanHost.isEmpty ? "127.0.0.1" : cleanHost, port: 47471)
        }
    }

    func discoverHub() {
        DispatchQueue.global(qos: .utility).async {
            let fd = Darwin.socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)
            guard fd >= 0 else { return }
            defer { Darwin.close(fd) }
            var yes: Int32 = 1
            setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, socklen_t(MemoryLayout<Int32>.size))
            var addr = sockaddr_in()
            addr.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
            addr.sin_family = sa_family_t(AF_INET)
            addr.sin_port = UInt16(47473).bigEndian
            addr.sin_addr.s_addr = INADDR_BROADCAST
            let probe = Array("STUDIOCAM_DISCOVER".utf8)
            withUnsafePointer(to: &addr) {
                $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { sa in
                    _ = Darwin.sendto(fd, probe, probe.count, 0, sa, socklen_t(MemoryLayout<sockaddr_in>.size))
                }
            }
        }
    }

    private func startDiscoveryListener() {
        guard !discoveryActive else { return }
        discoveryActive = true
        DispatchQueue.global(qos: .utility).async { [weak self] in
            guard let self = self else { return }
            let fd = Darwin.socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)
            guard fd >= 0 else { return }
            self.discoveryFd = fd
            var yes: Int32 = 1
            setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, socklen_t(MemoryLayout<Int32>.size))
            setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, socklen_t(MemoryLayout<Int32>.size))

            var bindAddr = sockaddr_in()
            bindAddr.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
            bindAddr.sin_family = sa_family_t(AF_INET)
            bindAddr.sin_port = UInt16(47473).bigEndian
            bindAddr.sin_addr.s_addr = INADDR_ANY.bigEndian

            let bound = withUnsafePointer(to: &bindAddr) {
                $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { sa in
                    Darwin.bind(fd, sa, socklen_t(MemoryLayout<sockaddr_in>.size))
                }
            }
            guard bound == 0 else {
                Darwin.close(fd)
                return
            }

            self.discoverHub()
            var buf = [UInt8](repeating: 0, count: 1024)
            var sender = sockaddr_in()
            while self.discoveryActive {
                var slen = socklen_t(MemoryLayout<sockaddr_in>.size)
                let n = withUnsafeMutablePointer(to: &sender) {
                    $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { sa in
                        Darwin.recvfrom(fd, &buf, buf.count, 0, sa, &slen)
                    }
                }
                if n <= 0 { break }
                let data = Data(buf[0..<n])
                if let obj = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
                   (obj["type"] as? String) == "hub_beacon" {
                    let ipCStr = inet_ntoa(sender.sin_addr)
                    if let ipCStr = ipCStr {
                        let ip = String(cString: ipCStr)
                        let hostName = (obj["hostName"] as? String) ?? ip
                        if !ip.hasPrefix("127.") {
                            DispatchQueue.main.async {
                                self.discoveredHubs[ip] = hostName
                                if !self.isControlConnected && (self.hubHost.isEmpty || ip != self.hubHost) {
                                    self.updateHubHost(ip)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    private func startMediaTcpListener(port: UInt16) {
        do {
            let params = NWParameters.tcp
            params.allowLocalEndpointReuse = true
            let listener = try NWListener(using: params, on: NWEndpoint.Port(rawValue: port)!)
            listener.newConnectionHandler = { [weak self] conn in
                self?.mediaConn?.cancel()
                self?.mediaConn = conn
                conn.stateUpdateHandler = { state in
                    if state == .ready, let self = self {
                        // Say who we are, so OBS can link this stream (USB included) to our tally
                        let hello = Self.packMediaFrameBytes(type: 7, flags: 0, ptsUs: 0, payload: Data(self.deviceId.utf8))
                        conn.send(content: hello, completion: .contentProcessed { _ in })
                    }
                    DispatchQueue.main.async {
                        self?.isMediaConnected = (state == .ready)
                        if state == .ready {
                            self?.onMediaClientConnected?()
                        }
                    }
                }
                conn.start(queue: self?.sendQueue ?? .global())
                self?.readMediaIncoming(conn)
            }
            listener.start(queue: sendQueue)
            self.mediaListener = listener
        } catch {
            print("[MediaListener] failed: \(error)")
        }
    }

    private func readMediaIncoming(_ conn: NWConnection) {
        conn.receive(minimumIncompleteLength: 16, maximumLength: 16) { [weak self] hdrData, _, isComplete, err in
            guard let self = self, let hdrData = hdrData, hdrData.count == 16, err == nil, !isComplete else { return }
            let type = hdrData[2]
            let payloadLen = hdrData.subdata(in: 12..<16).withUnsafeBytes { $0.load(as: UInt32.self).bigEndian }
            if payloadLen == 0 {
                self.readMediaIncoming(conn)
                return
            }
            conn.receive(minimumIncompleteLength: Int(payloadLen), maximumLength: Int(payloadLen)) { payload, _, _, err2 in
                if let payload = payload, err2 == nil, type == 3 {
                    self.onIntercomPacket?(payload)
                }
                self.readMediaIncoming(conn)
            }
        }
    }

    private func startIntercomUdpListener(port: UInt16) {
        do {
            let params = NWParameters.udp
            params.allowLocalEndpointReuse = true
            let listener = try NWListener(using: params, on: NWEndpoint.Port(rawValue: port)!)
            listener.newConnectionHandler = { [weak self] conn in
                conn.start(queue: self?.sendQueue ?? .global())
                self?.readUdpLoop(conn)
            }
            listener.start(queue: sendQueue)
            self.intercomUdpListener = listener
        } catch {
            print("[IntercomUDP] failed: \(error)")
        }
    }

    private func readUdpLoop(_ conn: NWConnection) {
        conn.receiveMessage { [weak self] data, _, _, err in
            if let data = data, !data.isEmpty, err == nil {
                self?.onIntercomPacket?(data)
            }
            if err == nil {
                self?.readUdpLoop(conn)
            }
        }
    }

    private func startHeartbeatTimerOnSendQueue() {
        heartbeatTimer?.cancel()
        let timer = DispatchSource.makeTimerSource(queue: sendQueue)
        timer.schedule(deadline: .now() + 2.5, repeating: 2.5)
        timer.setEventHandler { [weak self] in
            guard let self = self else { return }
            if self.controlReadyOnSendQueue {
                let ts = Int(Date().timeIntervalSince1970 * 1000)
                self.sendControlJson(["type": "ping", "ts": ts])
                if Date().timeIntervalSince(self.lastControlRxDate) > 6.5 {
                    self.markControlDisconnectedAndScheduleReconnect(host: self.activeHostOnSendQueue.isEmpty ? "127.0.0.1" : self.activeHostOnSendQueue, port: 47471)
                }
            } else if self.activeHostOnSendQueue.isEmpty {
                self.discoverHub()
            }
        }
        timer.resume()
        heartbeatTimer = timer
    }

    private func markControlDisconnectedAndScheduleReconnect(host: String, port: UInt16) {
        controlReadyOnSendQueue = false
        controlGeneration &+= 1
        let gen = controlGeneration
        controlConn?.cancel()
        controlConn = nil
        let wasConnected = hasEverConnectedControl
        DispatchQueue.main.async {
            self.isControlConnected = false
            if wasConnected {
                self.isConnectionLost = true
                self.tallyState = .standby
            }
        }
        scheduleControlReconnect(host: host, port: port, gen: gen)
    }

    private func scheduleControlReconnect(host: String, port: UInt16, gen: UInt64) {
        sendQueue.asyncAfter(deadline: .now() + 2.0) { [weak self] in
            guard let self = self, self.controlGeneration == gen else { return }
            let target = self.activeHostOnSendQueue.isEmpty ? host : self.activeHostOnSendQueue
            self.connectControl(host: target.isEmpty ? "127.0.0.1" : target, port: port)
        }
    }

    private func connectControl(host: String, port: UInt16) {
        controlGeneration &+= 1
        let gen = controlGeneration
        let targetHost = host.isEmpty ? "127.0.0.1" : host

        controlConn?.cancel()
        intercomUdp?.cancel()

        let endpoint = NWEndpoint.hostPort(host: NWEndpoint.Host(targetHost), port: NWEndpoint.Port(rawValue: port)!)
        let conn = NWConnection(to: endpoint, using: .tcp)
        self.controlConn = conn

        let udp = NWConnection(to: NWEndpoint.hostPort(host: NWEndpoint.Host(targetHost), port: 47472), using: .udp)
        udp.start(queue: sendQueue)
        self.intercomUdp = udp

        conn.stateUpdateHandler = { [weak self] state in
            guard let self = self, self.controlGeneration == gen else { return }
            switch state {
            case .ready:
                self.controlReadyOnSendQueue = true
                self.hasEverConnectedControl = true
                self.lastControlRxDate = Date()
                self.rxControlBuf.removeAll(keepingCapacity: true)
                DispatchQueue.main.async {
                    self.isControlConnected = true
                    self.isConnectionLost = false
                    self.authErrorReason = nil
                }
                self.sendHello()
                self.readControlLoop(conn, gen: gen, host: targetHost, port: port)
            case .waiting, .failed, .cancelled:
                // Reconnect on clean close, OBS not yet running (.waiting), or drop (#16)
                self.markControlDisconnectedAndScheduleReconnect(host: targetHost, port: port)
            default:
                break
            }
        }
        conn.start(queue: sendQueue)
    }

    private func readControlLoop(_ conn: NWConnection, gen: UInt64, host: String, port: UInt16) {
        conn.receive(minimumIncompleteLength: 1, maximumLength: 65536) { [weak self] data, _, isComplete, err in
            guard let self = self, self.controlGeneration == gen else { return }
            if let data = data, !data.isEmpty {
                self.lastControlRxDate = Date()
                self.rxControlBuf.append(data)
                while let nlRange = self.rxControlBuf.firstRange(of: Data([0x0A])) {
                    let line = self.rxControlBuf.subdata(in: 0..<nlRange.lowerBound)
                    self.rxControlBuf.removeSubrange(0..<nlRange.upperBound)
                    if !line.isEmpty {
                        if let obj = try? JSONSerialization.jsonObject(with: line) as? [String: Any],
                           let msgType = obj["type"] as? String {
                            if msgType == "ping" {
                                self.sendControlJson(["type": "pong", "ts": obj["ts"] ?? 0])
                                continue
                            } else if msgType == "pong" {
                                continue
                            } else if msgType == "hello_ack" {
                                self.myCamId = UInt32(clamping: (obj["camId"] as? Int) ?? 1)
                            } else if msgType == "auth_error" {
                                let reason = (obj["reason"] as? String) ?? "Invalid StudioCam PIN"
                                DispatchQueue.main.async {
                                    self.authErrorReason = reason
                                }
                            }
                        }
                        self.onControlMessage?(line)
                    }
                }
            }
            if isComplete || err != nil {
                // OBS closed or Wi-Fi dropped; trigger clean reconnect (#16)
                self.markControlDisconnectedAndScheduleReconnect(host: host, port: port)
            } else {
                self.readControlLoop(conn, gen: gen, host: host, port: port)
            }
        }
    }

    func sendControlJson(_ dict: [String: Any]) {
        guard let data = try? JSONSerialization.data(withJSONObject: dict) else { return }
        var line = data
        line.append(0x0A)
        controlConn?.send(content: line, completion: .contentProcessed { _ in })
    }

    private func sendHello() {
        UIDevice.current.isBatteryMonitoringEnabled = true
        let pct = Int(max(0, UIDevice.current.batteryLevel * 100))
        sendControlJson([
            "type": "hello",
            "role": "camera",
            "pin": activePinOnSendQueue,
            "deviceId": deviceId,
            "name": deviceName,
            "os": "ios",
            "transport": "wifi_or_usb",
            "lenses": ["ultra_wide", "wide", "telephoto"],
            "codecs": ["h264", "hevc"],
            "batteryPct": pct,
            "thermal": "nominal",
            "headsetConnected": initialHeadsetConnected,
            "intercomMode": "ifb_one_way"
        ])
    }

    func sendTelemetry(headsetConnected: Bool, mode: IntercomMode, videoPaused: Bool = false) {
        UIDevice.current.isBatteryMonitoringEnabled = true
        let pct = Int(max(0, UIDevice.current.batteryLevel * 100))
        sendControlJson([
            "type": "telemetry",
            "batteryPct": pct,
            "headsetConnected": headsetConnected,
            "intercomMode": mode.rawValue,
            "videoPaused": videoPaused
        ])
    }

    func sendCueAck(_ cue: String) {
        sendControlJson([
            "type": "cue_ack",
            "deviceId": deviceId,
            "cue": cue,
            "status": "copy"
        ])
        DispatchQueue.main.async {
            self.activeCue = nil
        }
    }

    func updateTally(_ payload: TallyPayload) {
        let prev = tallyState
        tallyState = payload.state
        programScene = payload.programScene ?? ""
        previewScene = payload.previewScene ?? ""
        isOnAir = (payload.onAir?.streaming ?? false) || (payload.onAir?.recording ?? false)

        if prev != .program && payload.state == .program {
            UIImpactFeedbackGenerator(style: .heavy).impactOccurred()
        } else if prev == .program && payload.state != .program {
            UINotificationFeedbackGenerator().notificationOccurred(.success)
        }
    }

    func sendVideoNAL(_ payload: Data, isKeyframe: Bool, isHevc: Bool, ptsUs: UInt64) {
        guard let conn = mediaConn, conn.state == .ready else { return }
        var flags: UInt8 = isHevc ? 0x02 : 0x01
        if isKeyframe { flags |= 0x10 }
        let frame = Self.packMediaFrameBytes(type: 1, flags: flags, ptsUs: ptsUs, payload: payload)

        // On slow Wi-Fi drop frames instead of queueing them up, or the picture falls seconds behind
        videoLock.lock()
        if queuedVideoBytes > Self.maxQueuedVideoBytes { skipUntilKeyframe = true }
        else if isKeyframe { skipUntilKeyframe = false }
        let skip = skipUntilKeyframe
        if !skip { queuedVideoBytes += frame.count }
        videoLock.unlock()
        if skip { return }

        conn.send(content: frame, completion: .contentProcessed { [weak self] _ in
            guard let self = self else { return }
            self.videoLock.lock()
            self.queuedVideoBytes -= frame.count
            self.videoLock.unlock()
        })
    }

    func sendFaceMeta(rect: CGRect, confidence: Float) {
        guard let conn = mediaConn, conn.state == .ready else { return }
        var payload = Data(capacity: 20)
        for v in [Float(rect.origin.x), Float(rect.origin.y), Float(rect.width), Float(rect.height), confidence] {
            var be = v.bitPattern.bigEndian
            payload.append(Data(bytes: &be, count: 4))
        }
        let pts = UInt64(CACurrentMediaTime() * 1_000_000)
        conn.send(content: Self.packMediaFrameBytes(type: 4, flags: 0, ptsUs: pts, payload: payload), completion: .contentProcessed { _ in })
    }

    func sendIntercomPcm(_ pcm: Data, targetCamId: UInt32, isDirector: Bool) {
        let chunks = Self.chunkIntercomPcm(pcm)
        guard !chunks.isEmpty else { return }

        sendQueue.async { [weak self] in
            guard let self = self else { return }
            let useTcpMediaRelay = (self.activeHostOnSendQueue == "127.0.0.1") || !self.controlReadyOnSendQueue
            let canSendUdp = (self.activeHostOnSendQueue != "127.0.0.1") && self.intercomUdp != nil

            for chunk in chunks {
                self.seq &+= 1
                let pkt = Self.packIntercomPcmPacket(
                    pcm: chunk,
                    srcCamId: self.myCamId,
                    targetCamId: targetCamId,
                    seq: self.seq,
                    isDirector: isDirector
                )
                if canSendUdp {
                    self.intercomUdp?.send(content: pkt, completion: .contentProcessed { _ in })
                }
                if useTcpMediaRelay, let conn = self.mediaConn, conn.state == .ready {
                    let pts = UInt64(CACurrentMediaTime() * 1_000_000)
                    let framed = Self.packMediaFrameBytes(type: 3, flags: 0x10, ptsUs: pts, payload: pkt)
                    conn.send(content: framed, completion: .contentProcessed { _ in })
                }
            }
        }
    }

    static func chunkIntercomPcm(_ pcm: Data, chunkBytes: Int = 960) -> [Data] {
        guard !pcm.isEmpty, chunkBytes > 0 else { return [] }
        if pcm.count <= chunkBytes {
            return [pcm]
        }
        var result: [Data] = []
        result.reserveCapacity((pcm.count + chunkBytes - 1) / chunkBytes)
        var offset = pcm.startIndex
        while offset < pcm.endIndex {
            let end = pcm.index(offset, offsetBy: chunkBytes, limitedBy: pcm.endIndex) ?? pcm.endIndex
            result.append(pcm.subdata(in: offset..<end))
            offset = end
        }
        return result
    }

    static func packIntercomPcmPacket(pcm: Data, srcCamId: UInt32, targetCamId: UInt32, seq: UInt32, isDirector: Bool) -> Data {
        var pkt = Data(capacity: 18 + pcm.count)
        let flags: UInt8 = (isDirector ? 0x03 : 0x01) | 0x08
        pkt.append(contentsOf: [0x53, 0x49, 2, flags])
        var srcBE = srcCamId.bigEndian
        var tgtBE = targetCamId.bigEndian
        var seqBE = seq.bigEndian
        var lenBE = UInt16(pcm.count).bigEndian
        pkt.append(Data(bytes: &srcBE, count: 4))
        pkt.append(Data(bytes: &tgtBE, count: 4))
        pkt.append(Data(bytes: &seqBE, count: 4))
        pkt.append(Data(bytes: &lenBE, count: 2))
        pkt.append(pcm)
        return pkt
    }

    static func packMediaFrameBytes(type: UInt8, flags: UInt8, ptsUs: UInt64, payload: Data) -> Data {
        var hdr = Data(capacity: 16 + payload.count)
        hdr.append(contentsOf: [0x53, 0x43, type, flags])
        var ptsBE = ptsUs.bigEndian
        var lenBE = UInt32(payload.count).bigEndian
        hdr.append(Data(bytes: &ptsBE, count: 8))
        hdr.append(Data(bytes: &lenBE, count: 4))
        hdr.append(payload)
        return hdr
    }
}
