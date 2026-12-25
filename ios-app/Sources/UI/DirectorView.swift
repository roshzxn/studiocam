import SwiftUI

struct DirectorView: View {
    @EnvironmentObject var transport: StudioCamTransport
    @EnvironmentObject var intercom: IntercomEngine

    var body: some View {
        NavigationView {
            List {
                if let roster = transport.roster {
                    Section("OBS Status") {
                        HStack {
                            Text("Program: \(roster.programScene)")
                                .foregroundColor(.red).bold()
                            Spacer()
                            if roster.studioMode {
                                Text("Preview: \(roster.previewScene)")
                                    .foregroundColor(.green)
                            }
                        }
                        ScrollView(.horizontal, showsIndicators: false) {
                            HStack {
                                ForEach(roster.scenes, id: \.self) { scene in
                                    Button(scene) {
                                        transport.sendControlJson([
                                            "type": "obs_cmd",
                                            "action": roster.studioMode ? "set_preview_scene" : "set_program_scene",
                                            "scene": scene,
                                            "pin": "1234"
                                        ])
                                    }
                                    .buttonStyle(.bordered)
                                }
                            }
                        }
                    }

                    Section("Connected Cameras") {
                        ForEach(roster.cameras) { cam in
                            VStack(alignment: .leading, spacing: 8) {
                                HStack {
                                    Text("#\(cam.camId) \(cam.name)").bold()
                                    Spacer()
                                    Text(cam.tally.rawValue.uppercased())
                                        .font(.caption.bold())
                                        .padding(.horizontal, 8)
                                        .padding(.vertical, 3)
                                        .background(cam.tally == .program ? Color.red : cam.tally == .preview ? Color.green : Color.gray)
                                        .foregroundColor(cam.tally == .preview ? .black : .white)
                                        .clipShape(Capsule())
                                }
                                HStack(spacing: 8) {
                                    ForEach(["ZOOM IN", "WIDER", "HOLD", "FOCUS"], id: \.self) { cue in
                                        Button(cue) {
                                            transport.sendControlJson([
                                                "type": "director_cue",
                                                "targetDeviceId": cam.deviceId,
                                                "from": "Mobile Director",
                                                "cue": cue,
                                                "pttActive": false
                                            ])
                                        }
                                        .font(.caption2.bold())
                                        .buttonStyle(.borderedProminent)
                                    }
                                }
                            }
                            .padding(.vertical, 4)
                        }
                    }
                } else {
                    Text("Waiting for OBS Studio Hub (\(transport.hubHost):47471)...")
                        .foregroundColor(.secondary)
                }
            }
            .navigationTitle("Mobile Director")
        }
    }
}
