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
    @State private var showLensRail = true
    @State private var showToolsRail = true
    @State private var showScenesBar = true
    @State private var cleanMode = false
    @State private var focusPoint: CGPoint?
    @State private var baseZoom: CGFloat = 1.0

    var body: some View {
        GeometryReader { geo in
            ZStack {
                CameraPreviewLayer(session: camera.session)
                    .ignoresSafeArea()
                    .contentShape(Rectangle())
                    .gesture(
                        MagnificationGesture()
                            .onChanged { scale in
                                camera.setZoom(baseZoom * scale)
                            }
                            .onEnded { _ in
                                baseZoom = camera.zoomFactor
                            }
                    )
                    .onTapGesture { loc in
                        if cleanMode {
                            cleanMode = false
                            return
                        }
                        focusPoint = loc
                        let norm = CGPoint(
                            x: max(0, min(1, loc.x / max(1, geo.size.width))),
                            y: max(0, min(1, loc.y / max(1, geo.size.height)))
                        )
                        camera.focusAtNormalizedPoint(norm)
                        DispatchQueue.main.asyncAfter(deadline: .now() + 1.4) {
                            focusPoint = nil
                        }
                    }

                if let fp = focusPoint {
                    RoundedRectangle(cornerRadius: 8)
                        .stroke(Color.yellow, lineWidth: 2)
                        .frame(width: 64, height: 64)
                        .position(fp)
                        .allowsHitTesting(false)
                }

                if camera.videoPaused {
                    Color.black.opacity(0.95)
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
                            transport.sendTelemetry(headsetConnected: intercom.headsetConnected, mode: intercom.mode, videoPaused: false)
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
                    isConnectionLost: transport.isConnectionLost,
                    cue: transport.activeCue,
                    onAckCue: { cue in transport.sendCueAck(cue) }
                )

                if !cleanMode {
                    VStack {
                        HStack(spacing: 6) {
                            Spacer()
                            Label(
                                intercom.headsetConnected ? "IFB" : "MUTED",
                                systemImage: intercom.headsetConnected ? "headphones" : "speaker.slash.fill"
                            )
                            .font(.caption2.bold())
                            .padding(.horizontal, 9)
                            .padding(.vertical, 6)
                            .background(intercom.headsetConnected ? Color.green.opacity(0.9) : Color.orange.opacity(0.9))
                            .foregroundColor(.black)
                            .clipShape(Capsule())

                            toggleChip("LENS", active: showLensRail) { showLensRail.toggle() }
                            toggleChip("TOOLS", active: showToolsRail) { showToolsRail.toggle() }
                            toggleChip("SCENES", active: showScenesBar) { showScenesBar.toggle() }
                            toggleChip("CLEAN", active: false) { cleanMode = true }

                            Button {
                                showSettings.toggle()
                            } label: {
                                Image(systemName: "slider.horizontal.3")
                                    .font(.caption.bold())
                                    .padding(8)
                                    .background(Color.black.opacity(0.75))
                                    .foregroundColor(.yellow)
                                    .clipShape(Circle())
                            }
                        }
                        .padding(.horizontal, 12)
                        .padding(.top, 10)

                        Spacer()

                        HStack(alignment: .bottom) {
                            if showLensRail {
                                VStack(spacing: 6) {
                                    ForEach(CameraLensKind.allCases) { lens in
                                        Button(lens.displayLabel) {
                                            camera.switchLens(lens)
                                        }
                                        .font(.caption2.bold())
                                        .frame(width: 52, height: 30)
                                        .background(camera.activeLens == lens ? Color.yellow : Color.black.opacity(0.75))
                                        .foregroundColor(camera.activeLens == lens ? .black : .white)
                                        .clipShape(Capsule())
                                    }
                                    Button("⚡ LED") {
                                        camera.toggleTorch()
                                    }
                                    .font(.caption2.bold())
                                    .frame(width: 52, height: 30)
                                    .background(camera.torchEnabled ? Color.yellow : Color.black.opacity(0.75))
                                    .foregroundColor(camera.torchEnabled ? .black : .white)
                                    .clipShape(Capsule())
                                }
                                .padding(6)
                                .background(Color.black.opacity(0.65))
                                .clipShape(RoundedRectangle(cornerRadius: 16))
                            }

                            Spacer()

                            if showScenesBar,
                               let roster = transport.roster,
                               (roster.allowMobileSceneSwitch ?? false) {
                                let customSlots: [CustomSceneSlot] = {
                                    if let custom = roster.customScenes, !custom.isEmpty {
                                        return custom
                                    }
                                    return roster.scenes.map { CustomSceneSlot(label: $0, scene: $0, mode: "program_or_cut") }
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
                                                    .background(isLive ? Color.red : (isPvw ? Color.green : Color.black.opacity(0.75)))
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
                                        .padding(.horizontal, 12)
                                        .padding(.vertical, 6)
                                    }
                                    .background(Color.black.opacity(0.7))
                                    .clipShape(Capsule())
                                }
                            }

                            Spacer()

                            if showToolsRail {
                                VStack(spacing: 6) {
                                    Button(camera.videoPaused ? "▶ PLAY" : "PAUSE") {
                                        let nextPaused = !camera.videoPaused
                                        camera.setVideoPaused(nextPaused)
                                        transport.sendTelemetry(headsetConnected: intercom.headsetConnected, mode: intercom.mode, videoPaused: nextPaused)
                                    }
                                    .font(.caption2.bold())
                                    .frame(width: 72, height: 32)
                                    .background(camera.videoPaused ? Color.green : Color.gray.opacity(0.8))
                                    .foregroundColor(camera.videoPaused ? .black : .white)
                                    .clipShape(Capsule())

                                    Button("👍 COPY") {
                                        transport.sendCueAck(transport.activeCue?.cue ?? "READY")
                                    }
                                    .font(.caption2.bold())
                                    .frame(width: 72, height: 32)
                                    .background(Color.blue)
                                    .foregroundColor(.white)
                                    .clipShape(Capsule())

                                    Text(intercom.isPttActive ? "TALK..." : "🎙 PTT")
                                        .font(.caption2.bold())
                                        .frame(width: 72, height: 36)
                                        .background(intercom.isPttActive ? Color.red : Color.orange)
                                        .foregroundColor(.white)
                                        .clipShape(Capsule())
                                        .gesture(
                                            DragGesture(minimumDistance: 0)
                                                .onChanged { _ in if !intercom.isPttActive { intercom.setPttPressed(true) } }
                                                .onEnded { _ in intercom.setPttPressed(false) }
                                        )
                                }
                                .padding(6)
                                .background(Color.black.opacity(0.65))
                                .clipShape(RoundedRectangle(cornerRadius: 16))
                            }
                        }
                        .padding(.horizontal, 12)
                        .padding(.bottom, 10)
                    }
                }
            }
        }
        .sheet(isPresented: $showSettings) {
            NavigationView {
                Form {
                    Section("OBS Hub Connection") {
                        TextField("OBS PC IP (blank = Auto / USB)", text: $transport.hubHost)
                            .keyboardType(.decimalPad)
                        TextField("Pairing PIN (from OBS Dock)", text: $transport.pairingPin)
                            .keyboardType(.numberPad)
                        if let err = transport.authErrorReason {
                            Text(err).font(.caption).foregroundColor(.red)
                        }
                        if !transport.discoveredHubs.isEmpty {
                            ForEach(Array(transport.discoveredHubs.keys.sorted()), id: \.self) { ip in
                                Button("Use \(transport.discoveredHubs[ip] ?? ip) (\(ip))") {
                                    transport.updateHubHost(ip, pin: transport.pairingPin)
                                }
                            }
                        }
                        Button("Auto-Discover OBS PC (UDP)") { transport.discoverHub() }
                        Button("Connect / Save PIN") {
                            transport.updateHubHost(transport.hubHost, pin: transport.pairingPin)
                        }
                    }
                    Section("Video Format") {
                        Toggle("1080p Full HD (Off = 720p)", isOn: $camera.is1080p)
                            .onChange(of: camera.is1080p) { _ in
                                camera.setFormat(is1080p: camera.is1080p, fps: camera.fps, useHevc: camera.useHevc)
                            }
                        Picker("Frame Rate", selection: $camera.fps) {
                            Text("30 FPS").tag(30)
                            Text("60 FPS").tag(60)
                        }
                        .onChange(of: camera.fps) { _ in
                            camera.setFormat(is1080p: camera.is1080p, fps: camera.fps, useHevc: camera.useHevc)
                        }
                        Toggle("HEVC (H.265)", isOn: $camera.useHevc)
                            .onChange(of: camera.useHevc) { _ in
                                camera.setFormat(is1080p: camera.is1080p, fps: camera.fps, useHevc: camera.useHevc)
                            }
                    }
                    Section("Manual Camera") {
                        Slider(value: $camera.iso, in: 50...3200) { Text("ISO") }
                            onEditingChanged: { _ in camera.setManualISO(camera.iso) }
                        Slider(value: $camera.wbKelvin, in: 2500...8000) { Text("WB") }
                            onEditingChanged: { _ in camera.setManualWhiteBalance(kelvin: camera.wbKelvin) }
                        Slider(value: $camera.focusDist, in: 0...1) { Text("Focus") }
                            onEditingChanged: { _ in camera.setManualFocus(camera.focusDist) }
                        Button("Reset Auto AE / AF / AWB") { camera.resetToAuto() }
                    }
                    Section("Intercom") {
                        Picker("Mode", selection: $intercom.mode) {
                            Text("One-Way IFB (Recommended)").tag(IntercomMode.ifbOneWay)
                            Text("Two-Way Walkie PTT").tag(IntercomMode.walkieTwoWay)
                        }
                        .onChange(of: intercom.mode) { newMode in
                            intercom.configureAudioSessionOnce(mode: newMode)
                            transport.sendTelemetry(
                                headsetConnected: intercom.headsetConnected,
                                mode: newMode,
                                videoPaused: camera.videoPaused
                            )
                        }
                        Toggle("Allow Speaker (Rehearsal Only)", isOn: $intercom.allowSpeakerOverride)
                    }
                }
                .navigationTitle("StudioCam Pro")
            }
        }
    }

    private func toggleChip(_ title: String, active: Bool, action: @escaping () -> Void) -> some View {
        Button(title, action: action)
            .font(.caption2.bold())
            .padding(.horizontal, 8)
            .padding(.vertical, 6)
            .background(Color.black.opacity(0.75))
            .foregroundColor(active ? .cyan : .gray)
            .clipShape(Capsule())
    }
}
