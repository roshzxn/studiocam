import SwiftUI

@main
struct StudioCamApp: App {
    @Environment(\.scenePhase) private var scenePhase
    @StateObject private var transport = StudioCamTransport()
    @StateObject private var camera = CameraEngine()
    @StateObject private var intercom = IntercomEngine()

    var body: some Scene {
        WindowGroup {
            CameraView()
                .environmentObject(transport)
                .environmentObject(camera)
                .environmentObject(intercom)
                .preferredColorScheme(.dark)
                .onAppear {
                    guard ProcessInfo.processInfo.environment["XCTestConfigurationFilePath"] == nil else {
                        return
                    }
                    UIApplication.shared.isIdleTimerDisabled = true
                    intercom.configureAudioSessionOnce(mode: .ifbOneWay)
                    camera.start { nalData, isKeyframe, isHevc, ptsUs in
                        transport.sendVideoNAL(nalData, isKeyframe: isKeyframe, isHevc: isHevc, ptsUs: ptsUs)
                    } onFaceDetected: { rect, conf in
                        transport.sendFaceMeta(rect: rect, confidence: conf)
                    }
                    transport.onMediaClientConnected = {
                        camera.requestSyncFrame()
                    }
                    transport.onControlMessage = { jsonData in
                        handleControlJson(jsonData)
                    }
                    transport.onIntercomPacket = { packet in
                        intercom.receiveIntercomPacket(packet)
                    }
                    intercom.onTransmitPcm = { pcmData, targetCamId in
                        transport.sendIntercomPcm(pcmData, targetCamId: targetCamId, isDirector: false)
                    }
                    intercom.onHeadsetChanged = { connected in
                        transport.sendTelemetry(headsetConnected: connected, mode: intercom.mode, videoPaused: camera.videoPaused)
                    }
                    transport.startServersAndConnect(
                        deviceName: UIDevice.current.name,
                        headsetConnected: IntercomEngine.isHeadsetRouteConnected()
                    )
                }
                .onChange(of: scenePhase) { newPhase in
                    if newPhase == .active {
                        UIApplication.shared.isIdleTimerDisabled = true
                    }
                }
        }
    }

    private func handleControlJson(_ data: Data) {
        guard let obj = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              let type = obj["type"] as? String else { return }

        let decoder = JSONDecoder()
        switch type {
        case "tally_state":
            if let tally = try? decoder.decode(TallyPayload.self, from: data) {
                DispatchQueue.main.async {
                    transport.updateTally(tally)
                }
            }
        case "director_cue":
            if let cue = try? decoder.decode(DirectorCuePayload.self, from: data) {
                DispatchQueue.main.async {
                    transport.activeCue = cue
                    if (cue.pttActive ?? false) || !(cue.cue ?? "").isEmpty {
                        intercom.triggerCueHaptic()
                    }
                }
            }
        case "roster_sync":
            if let roster = try? decoder.decode(RosterSyncPayload.self, from: data) {
                DispatchQueue.main.async {
                    transport.roster = roster
                }
            }
        case "cam_set":
            if let cmd = try? decoder.decode(CamSetCommand.self, from: data) {
                camera.applyRemoteCommand(cmd)
            }
        default:
            break
        }
    }
}
