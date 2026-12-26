import SwiftUI

struct TallyOverlay: View {
    let state: TallyState
    let programScene: String
    let previewScene: String
    let isOnAir: Bool
    let isConnectionLost: Bool
    let cue: DirectorCuePayload?
    let onAckCue: (String) -> Void

    private var borderColor: Color {
        if isConnectionLost { return Color(red: 0.96, green: 0.62, blue: 0.04) }
        switch state {
        case .program: return Color(red: 1.0, green: 0.12, blue: 0.18)
        case .preview: return Color(red: 0.0, green: 0.90, blue: 0.46)
        case .standby: return Color(white: 0.22)
        }
    }

    private var pillLabel: String {
        if isConnectionLost { return "⚠ OBS CONNECTION LOST — TALLY STALE" }
        switch state {
        case .program:
            let air = isOnAir ? "ON AIR" : "LIVE"
            return programScene.isEmpty ? "● \(air)" : "● \(air) • \(programScene)"
        case .preview:
            return previewScene.isEmpty ? "◐ PREVIEW" : "◐ PREVIEW • \(previewScene)"
        case .standby:
            return "STANDBY"
        }
    }

    var body: some View {
        ZStack {
            RoundedRectangle(cornerRadius: 14)
                .strokeBorder(borderColor, lineWidth: (state == .standby && !isConnectionLost) ? 3 : 8)
                .shadow(color: (state == .standby && !isConnectionLost) ? .clear : borderColor.opacity(0.65), radius: 12)
                .ignoresSafeArea()

            VStack {
                HStack {
                    Text(pillLabel)
                        .font(.system(size: 15, weight: .black, design: .rounded))
                        .padding(.horizontal, 14)
                        .padding(.vertical, 6)
                        .background(borderColor)
                        .foregroundColor((state == .preview && !isConnectionLost) ? .black : .white)
                        .clipShape(Capsule())
                    Spacer()
                }
                .padding(.top, 10)
                .padding(.horizontal, 14)

                if let cue = cue, !(cue.cue ?? "").isEmpty {
                    HStack(spacing: 12) {
                        Text("\(cue.from ?? "DIRECTOR"): \(cue.cue ?? "")")
                            .font(.headline.bold())
                            .foregroundColor(.black)
                        Button("👍 COPY") {
                            onAckCue(cue.cue ?? "")
                        }
                        .padding(.horizontal, 12)
                        .padding(.vertical, 6)
                        .background(Color.black)
                        .foregroundColor(.white)
                        .clipShape(Capsule())
                    }
                    .padding(10)
                    .background(Color.yellow)
                    .clipShape(RoundedRectangle(cornerRadius: 12))
                    .padding(.top, 4)
                }

                Spacer()
            }
        }
        .allowsHitTesting(cue != nil)
    }
}
