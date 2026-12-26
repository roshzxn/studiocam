import XCTest
@testable import StudioCam

final class StudioCamProtocolTests: XCTestCase {

    func testMediaFrameHeaderLayout() {
        let payload = Data([0x00, 0x00, 0x00, 0x01, 0x65])
        let framed = StudioCamTransport.packMediaFrameBytes(type: 1, flags: 0x11, ptsUs: 123_456_789, payload: payload)
        XCTAssertEqual(framed.count, 16 + payload.count)
        XCTAssertEqual(framed[0], 0x53) // 'S'
        XCTAssertEqual(framed[1], 0x43) // 'C'
        XCTAssertEqual(framed[2], 1)
        XCTAssertEqual(framed[3], 0x11)
        let len = framed.subdata(in: 12..<16).withUnsafeBytes { $0.load(as: UInt32.self).bigEndian }
        XCTAssertEqual(Int(len), payload.count)
    }

    func testIntercomPcmHeaderLayout() {
        let pcm = Data(repeating: 0x2A, count: 960)
        let pkt = StudioCamTransport.packIntercomPcmPacket(pcm: pcm, srcCamId: 1, targetCamId: 0, seq: 7, isDirector: false)
        XCTAssertEqual(pkt.count, 18 + pcm.count)
        XCTAssertEqual(pkt[0], 0x53) // 'S'
        XCTAssertEqual(pkt[1], 0x49) // 'I'
        XCTAssertEqual(pkt[2], 2)
        XCTAssertEqual(pkt[3] & 0x08, 0x08) // PCM16 flag set
    }

    func testChunkIntercomPcmStaysUnderMtuWithoutDataLoss() {
        // 4096 stereo/mono samples = 8192 bytes (typical iOS AVAudioInputNode tap buffer size)
        let original = Data((0..<8192).map { UInt8($0 & 0xFF) })
        let chunks = StudioCamTransport.chunkIntercomPcm(original, chunkBytes: 960)
        XCTAssertEqual(chunks.count, 9) // 8 * 960 + 512 = 8192
        XCTAssertEqual(chunks.first?.count, 960)
        XCTAssertEqual(chunks.last?.count, 512)
        let reassembled = chunks.reduce(into: Data()) { $0.append($1) }
        XCTAssertEqual(reassembled, original)

        // Verify USB TCP relay wrapping (PacketType::IntercomOpus = 3, priority flag = 0x10)
        let siPkt = StudioCamTransport.packIntercomPcmPacket(
            pcm: chunks[0],
            srcCamId: 1,
            targetCamId: 0,
            seq: 1,
            isDirector: false
        )
        let usbFrame = StudioCamTransport.packMediaFrameBytes(type: 3, flags: 0x10, ptsUs: 55_000, payload: siPkt)
        XCTAssertEqual(usbFrame[0], 0x53)
        XCTAssertEqual(usbFrame[1], 0x43)
        XCTAssertEqual(usbFrame[2], 3)
        XCTAssertEqual(usbFrame[3], 0x10)
        XCTAssertEqual(usbFrame.count, 16 + 18 + 960)
    }

    func testIntercomDedupRejectsDuplicatePackets() {
        var dedup = IntercomDedup()
        let pcm = Data(repeating: 0x11, count: 960)
        let pkt1 = StudioCamTransport.packIntercomPcmPacket(pcm: pcm, srcCamId: 0, targetCamId: 1, seq: 42, isDirector: true)
        let pkt1Dup = Data(pkt1)
        let pkt2 = StudioCamTransport.packIntercomPcmPacket(pcm: pcm, srcCamId: 0, targetCamId: 1, seq: 43, isDirector: true)
        let pktOtherSrc = StudioCamTransport.packIntercomPcmPacket(pcm: pcm, srcCamId: 2, targetCamId: 1, seq: 42, isDirector: false)

        XCTAssertTrue(dedup.accept(packet: pkt1))
        XCTAssertFalse(dedup.accept(packet: pkt1Dup))
        XCTAssertTrue(dedup.accept(packet: pkt2))
        XCTAssertTrue(dedup.accept(packet: pktOtherSrc))
    }

    func testDecodeRosterWithCustomScenesAndRearLenses() throws {
        let json = """
        {
          "type": "roster_sync",
          "programScene": "Main",
          "previewScene": "Cam 2",
          "studioMode": true,
          "streaming": false,
          "recording": true,
          "allowMobileSceneSwitch": true,
          "customScenes": [{"label": "Main", "scene": "Main", "mode": "program_or_cut"}],
          "scenes": ["Main", "Cam 2"],
          "cameras": [{
            "camId": 1,
            "deviceId": "ios-test",
            "name": "iPhone 15 Pro",
            "sourceName": "iPhone 15 Pro",
            "os": "ios",
            "transport": "wifi",
            "batteryPct": 88,
            "thermal": "nominal",
            "headsetConnected": true,
            "videoPaused": false,
            "intercomMode": "ifb_one_way",
            "tally": "program",
            "lastAck": null,
            "lenses": ["ultra_wide", "wide", "telephoto"]
          }]
        }
        """.data(using: .utf8)!

        let roster = try JSONDecoder().decode(RosterSyncPayload.self, from: json)
        XCTAssertEqual(roster.programScene, "Main")
        XCTAssertEqual(roster.customScenes?.count, 1)
        XCTAssertEqual(roster.cameras.first?.lenses, ["ultra_wide", "wide", "telephoto"])
        XCTAssertEqual(CameraLensKind.allCases.map(\.rawValue), ["ultra_wide", "wide", "telephoto"])
    }
}
