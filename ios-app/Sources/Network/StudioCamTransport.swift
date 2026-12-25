import Foundation
import Network
import UIKit

final class StudioCamTransport: ObservableObject {
    @Published var hubHost: String = UserDefaults.standard.string(forKey: "hubHost") ?? "192.168.1.10"
    @Published var isControlConnected = false
    @Published var isMediaConnected = false
    @Published var tallyState: TallyState = .standby
    @Published var programScene: String = ""
    @Published var previewScene: String = ""
    @Published var isOnAir: Bool = false
    @Published var activeCue: DirectorCuePayload?
    @Published var roster: RosterSyncPayload?

    var onControlMessage: ((Data) -> Void)?
    var onIntercomOpus: ((Data) -> Void)?

    private var mediaListener: NWListener?
    private var mediaConn: NWConnection?
    private var controlConn: NWConnection?
    private var intercomUdp: NWConnection?
    private var intercomUdpListener: NWListener?
    private var seq: UInt32 = 0
    private var deviceId: String = UIDevice.current.identifierForVendor?.uuidString ?? UUID().uuidString
    private var deviceName: String = UIDevice.current.name
    private let sendQueue = DispatchQueue(label: "studiocam.tx", qos: .userInteractive)
    private var rxControlBuf = Data()

    func startServersAndConnect(deviceName: String) {
        self.deviceName = deviceName
        startMediaTcpListener(port: 47470)
        startIntercomUdpListener(port: 47472)
        connectControl(host: hubHost, port: 47471)
    }

    func updateHubHost(_ host: String) {
        hubHost = host
        UserDefaults.standard.set(host, forKey: "hubHost")
        controlConn?.cancel()
        connectControl(host: host, port: 47471)
    }

    // Listen on TCP 47470 so OBS plugin connects over either Wi-Fi or usbmuxd USB!
    private func startMediaTcpListener(port: UInt16) {
        do {
            let params = NWParameters.tcp
            params.allowLocalEndpointReuse = true
            let listener = try NWListener(using: params, on: NWEndpoint.Port(rawValue: port)!)
            listener.newConnectionHandler = { [weak self] conn in
                self?.mediaConn?.cancel()
                self?.mediaConn = conn
                conn.stateUpdateHandler = { state in
                    DispatchQueue.main.async {
                        self?.isMediaConnected = (state == .ready)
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
                    self.onIntercomOpus?(payload)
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
                self?.onIntercomOpus?(data)
            }
            if err == nil {
                self?.readUdpLoop(conn)
            }
        }
    }

    private func connectControl(host: String, port: UInt16) {
        let endpoint = NWEndpoint.hostPort(host: NWEndpoint.Host(host), port: NWEndpoint.Port(rawValue: port)!)
        let conn = NWConnection(to: endpoint, using: .tcp)
        self.controlConn = conn

        let udp = NWConnection(to: NWEndpoint.hostPort(host: NWEndpoint.Host(host), port: 47472), using: .udp)
        udp.start(queue: sendQueue)
        self.intercomUdp = udp

        conn.stateUpdateHandler = { [weak self] state in
            DispatchQueue.main.async {
                self?.isControlConnected = (state == .ready)
            }
            if state == .ready {
                self?.sendHello()
                self?.readControlLoop(conn)
            } else if case .failed = state {
                DispatchQueue.global().asyncAfter(deadline: .now() + 2.0) {
                    self?.connectControl(host: host, port: port)
                }
            }
        }
        conn.start(queue: sendQueue)
    }

    private func readControlLoop(_ conn: NWConnection) {
        conn.receive(minimumIncompleteLength: 1, maximumLength: 65536) { [weak self] data, _, isComplete, err in
            guard let self = self else { return }
            if let data = data {
                self.rxControlBuf.append(data)
                while let nlRange = self.rxControlBuf.firstRange(of: Data([0x0A])) {
                    let line = self.rxControlBuf.subdata(in: 0..<nlRange.lowerBound)
                    self.rxControlBuf.removeSubrange(0..<nlRange.upperBound)
                    if !line.isEmpty {
                        self.onControlMessage?(line)
                    }
                }
            }
            if !isComplete && err == nil {
                self.readControlLoop(conn)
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
            "deviceId": deviceId,
            "name": deviceName,
            "os": "ios",
            "transport": "wifi_or_usb",
            "lenses": ["ultra_wide", "wide", "telephoto", "front"],
            "codecs": ["h264", "hevc"],
            "batteryPct": pct,
            "thermal": "nominal",
            "headsetConnected": true,
            "intercomMode": "ifb_one_way"
        ])
    }

    func sendTelemetry(headsetConnected: Bool, mode: IntercomMode) {
        UIDevice.current.isBatteryMonitoringEnabled = true
        let pct = Int(max(0, UIDevice.current.batteryLevel * 100))
        sendControlJson([
            "type": "telemetry",
            "batteryPct": pct,
            "headsetConnected": headsetConnected,
            "intercomMode": mode.rawValue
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
        let frame = packMediaFrame(type: 1, flags: flags, ptsUs: ptsUs, payload: payload)
        conn.send(content: frame, completion: .contentProcessed { _ in })
    }

    func sendFaceMeta(rect: CGRect, confidence: Float) {
        guard let conn = mediaConn, conn.state == .ready else { return }
        var payload = Data(capacity: 20)
        for v in [Float(rect.origin.x), Float(rect.origin.y), Float(rect.width), Float(rect.height), confidence] {
            var be = v.bitPattern.bigEndian
            payload.append(Data(bytes: &be, count: 4))
        }
        let pts = UInt64(CACurrentMediaTime() * 1_000_000)
        conn.send(content: packMediaFrame(type: 4, flags: 0, ptsUs: pts, payload: payload), completion: .contentProcessed { _ in })
    }

    func sendIntercomOpus(_ opus: Data, targetCamId: UInt32, isDirector: Bool) {
        seq &+= 1
        var pkt = Data(capacity: 18 + opus.count)
        pkt.append(contentsOf: [0x53, 0x49, 2, isDirector ? 0x03 : 0x01])
        var src: UInt32 = 1
        var srcBE = src.bigEndian
        var tgtBE = targetCamId.bigEndian
        var seqBE = seq.bigEndian
        var lenBE = UInt16(opus.count).bigEndian
        pkt.append(Data(bytes: &srcBE, count: 4))
        pkt.append(Data(bytes: &tgtBE, count: 4))
        pkt.append(Data(bytes: &seqBE, count: 4))
        pkt.append(Data(bytes: &lenBE, count: 2))
        pkt.append(opus)
        intercomUdp?.send(content: pkt, completion: .contentProcessed { _ in })
    }

    private func packMediaFrame(type: UInt8, flags: UInt8, ptsUs: UInt64, payload: Data) -> Data {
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
