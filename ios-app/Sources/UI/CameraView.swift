import SwiftUI
import AVFoundation

struct CameraPreviewLayer: UIViewRepresentable {
    let session: AVCaptureSession

    func makeUIView(context: Context) -> PreviewUIView {
        let v = PreviewUIView()
        v.previewLayer.session = session
        v.previewLayer.videoGravity = .resizeAspectFill
        return v
    }

    func updateUIView(_ uiView: PreviewUIView, context: Context) {}

    final class PreviewUIView: UIView {
        override class var layerClass: AnyClass { AVCaptureVideoPreviewLayer.self }
        var previewLayer: AVCaptureVideoPreviewLayer { layer as! AVCaptureVideoPreviewLayer }
    }
}

struct CameraView: View {
    @EnvironmentObject var transport: StudioCamTransport
    @EnvironmentObject var camera: CameraEngine
    @EnvironmentObject var intercom: IntercomEngine
    @State private var showSettings = false

    var body: some View {
        ZStack {
            CameraPreviewLayer(session: camera.session)
                .ignoresSafeArea()

            if camera.videoPaused {
                Color.black.opacity(0.94)
                    .ignoresSafeArea()
                VStack(spacing: 12) {
                    ZStack {
                        Circle()
                            .stroke(LinearGradient(colors: [.red, .green], startPoint: .topLeading, endPoint: .bottomTrailing), lineWidth: 5)
                            .frame(width: 64, height: 64)
                        Circle()
                            .fill(Color.cyan)
                            .frame(width: 18, height: 18)
                    }
                    Text("CAMERA OFF (PAUSED)")
                        .font(.headline.bold())
                        .foregroundColor(.yellow)
                    Text("Sensor stopped • OBS deactivated")
                        .font(.caption)
                        .foregroundColor(.gray)
                    Button {
                        camera.setVideoPaused(false)
                        transport.sendControlJson(["type": "telemetry", "videoPaused": false])
                    } label: {
                        Text("▶ TURN CAMERA BACK ON")
                            .font(.subheadline.bold())
                            .padding(.horizontal, 18)
                            .padding(.vertical, 10)
                            .background(Color.green)
                            .foregroundColor(.black)
                            .clipShape(Capsule())
                    }
                }
            }

            TallyOverlay(
                state: transport.tallyState,
                programScene: transport.programScene,
                previewScene: transport.previewScene,
                isOnAir: transport.isOnAir,
                cue: transport.activeCue,
                onAckCue: { cue in transport.sendCueAck(cue) }
            )

            VStack {
                HStack {
                    Spacer()
                    HStack(spacing: 8) {
                        Label(
                            intercom.headsetConnected ? "Ear Ready" : "No Headset (Muted)",
                            systemImage: intercom.headsetConnected ? "headphones" : "speaker.slash.fill"
                        )
                        .font(.caption.bold())
                        .padding(.horizontal, 10)
                        .padding(.vertical, 6)
                        .background(intercom.headsetConnected ? Color.green.opacity(0.85) : Color.orange.opacity(0.9))
                        .foregroundColor(.black)
                        .clipShape(Capsule())

                        Button {
                            showSettings.toggle()
                        } label: {
                            Image(systemName: "slider.horizontal.3")
                                .padding(8)
                                .background(Color.black.opacity(0.65))
                                .clipShape(Circle())
                        }
                    }
                    .padding(12)
                }

                Spacer()

                if let roster = transport.roster,
                   (roster.allowMobileSceneSwitch ?? true) {
                    let customSlots: [CustomSceneSlot] = {
                        if let custom = roster.customScenes, !custom.isEmpty {
                            return custom
                        }
                        return roster.scenes.map { CustomSceneSlot(scene: $0, label: $0) }
                    }()
                    if !customSlots.isEmpty {
                        ScrollView(.horizontal, showsIndicators: false) {
                            HStack(spacing: 8) {
                                Text("1x PVW • 2x LIVE")
                                    .font(.caption2.bold())
                                    .foregroundColor(.gray)
                                ForEach(customSlots) { slot in
                                    let isLive = (slot.scene == roster.programScene)
                                    let isPvw = (roster.studioMode && slot.scene == roster.previewScene && !isLive)
                                    Text(isLive ? "● \(slot.label)" : (isPvw ? "◐ \(slot.label)" : slot.label))
                                        .font(.caption.bold())
                                        .padding(.horizontal, 12)
                                        .padding(.vertical, 7)
                                        .background(isLive ? Color.red : (isPvw ? Color.green : Color.black.opacity(0.7)))
                                        .foregroundColor(isPvw ? .black : .white)
                                        .clipShape(Capsule())
                                        .onTapGesture(count: 2) {
                                            transport.sendControlJson([
                                                "type": "obs_cmd",
                                                "action": "switch_custom_scene",
                                                "scene": slot.scene
                                            ])
                                        }
                                        .onTapGesture(count: 1) {
                                            transport.sendControlJson([
                                                "type": "obs_cmd",
                                                "action": "set_preview_scene",
                                                "scene": slot.scene
                                            ])
                                        }
                                }
                            }
                            .padding(.horizontal, 14)
                        }
                    }
                }

                // Bottom Pro Lens & Walkie-Talkie PTT Strip
                HStack(spacing: 12) {
                    ForEach(CameraLensKind.allCases) { lens in
                        Button(lens.displayLabel) {
                            camera.switchLens(lens)
                        }
                        .font(.caption.bold())
                        .padding(.horizontal, 10)
                        .padding(.vertical, 8)
                        .background(camera.activeLens == lens ? Color.yellow : Color.black.opacity(0.65))
                        .foregroundColor(camera.activeLens == lens ? .black : .white)
                        .clipShape(Capsule())
                    }

                    Spacer()

                    Button(camera.videoPaused ? "▶ PLAY" : "PAUSE") {
                        let nextPaused = !camera.videoPaused
                        camera.setVideoPaused(nextPaused)
                        transport.sendControlJson(["type": "telemetry", "videoPaused": nextPaused])
                    }
                    .font(.caption.bold())
                    .padding(.horizontal, 12)
                    .padding(.vertical, 9)
                    .background(camera.videoPaused ? Color.green : Color.gray.opacity(0.75))
                    .foregroundColor(camera.videoPaused ? .black : .white)
                    .clipShape(Capsule())

                    Button("👍 COPY") {
                        transport.sendCueAck(transport.activeCue?.cue ?? "READY")
                    }
                    .font(.caption.bold())
                    .padding(.horizontal, 12)
                    .padding(.vertical, 9)
                    .background(Color.blue)
                    .foregroundColor(.white)
                    .clipShape(Capsule())

                    Text(intercom.isPttActive ? "TALKING..." : "HOLD PTT")
                        .font(.caption.bold())
                        .padding(.horizontal, 16)
                        .padding(.vertical, 10)
                        .background(intercom.isPttActive ? Color.red : Color.orange)
                        .foregroundColor(.white)
                        .clipShape(Capsule())
                        .gesture(
                            DragGesture(minimumDistance: 0)
                                .onChanged { _ in if !intercom.isPttActive { intercom.setPttPressed(true) } }
                                .onEnded { _ in intercom.setPttPressed(false) }
                        )
                }
                .padding(.horizontal, 14)
                .padding(.bottom, 12)
            }
        }
        .sheet(isPresented: $showSettings) {
            NavigationView {
                Form {
                    Section("OBS Hub Connection") {
                        TextField("OBS PC IP", text: $transport.hubHost)
                            .keyboardType(.decimalPad)
                        Button("Reconnect Hub") { transport.updateHubHost(transport.hubHost) }
                    }
                    Section("Manual Camera") {
                        Slider(value: $camera.iso, in: 50...3200) { Text("ISO") }
                            onEditingChanged: { _ in camera.setManualISO(camera.iso) }
                        Slider(value: $camera.wbKelvin, in: 2500...8000) { Text("WB") }
                            onEditingChanged: { _ in camera.setManualWhiteBalance(kelvin: camera.wbKelvin) }
                        Slider(value: $camera.focusDist, in: 0...1) { Text("Focus") }
                            onEditingChanged: { _ in camera.setManualFocus(camera.focusDist) }
                    }
                    Section("Intercom") {
                        Picker("Mode", selection: $intercom.mode) {
                            Text("One-Way IFB (Recommended)").tag(IntercomMode.ifbOneWay)
                            Text("Two-Way Walkie PTT").tag(IntercomMode.walkieTwoWay)
                        }
                        Toggle("Allow Speaker (Rehearsal Only)", isOn: $intercom.allowSpeakerOverride)
                    }
                }
                .navigationTitle("StudioCam Settings")
            }
        }
    }
}
