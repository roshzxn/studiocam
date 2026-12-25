import AVFoundation
import VideoToolbox
import CoreMedia

final class VideoEncoder {
    private var session: VTCompressionSession?
    private let width: Int32
    private let height: Int32
    private let useHevc: Bool
    private let bitrate: Int
    private let fps: Int
    var onEncodedNAL: ((Data, Bool, Bool, UInt64) -> Void)?

    init(width: Int32 = 1920, height: Int32 = 1080, fps: Int = 30, bitrate: Int = 10_000_000, useHevc: Bool = false) {
        self.width = width
        self.height = height
        self.fps = fps
        self.bitrate = bitrate
        self.useHevc = useHevc
        setupSession()
    }

    deinit {
        if let s = session {
            VTCompressionSessionInvalidate(s)
        }
    }

    private func setupSession() {
        let codecType: CMVideoCodecType = useHevc ? kCMVideoCodecType_HEVC : kCMVideoCodecType_H264
        let callback: VTCompressionOutputCallback = { refCon, _, status, _, sampleBuffer in
            guard status == noErr, let refCon = refCon, let sampleBuffer = sampleBuffer else { return }
            let enc = Unmanaged<VideoEncoder>.fromOpaque(refCon).takeUnretainedValue()
            enc.handleEncodedBuffer(sampleBuffer)
        }
        var s: VTCompressionSession?
        let status = VTCompressionSessionCreate(
            allocator: nil,
            width: width,
            height: height,
            codecType: codecType,
            encoderSpecification: nil,
            imageBufferAttributes: nil,
            compressedDataAllocator: nil,
            outputCallback: callback,
            refcon: Unmanaged.passUnretained(self).toOpaque(),
            compressionSessionOut: &s
        )
        guard status == noErr, let session = s else { return }
        VTSessionSetProperty(session, key: kVTCompressionPropertyKey_RealTime, value: kCFBooleanTrue)
        VTSessionSetProperty(session, key: kVTCompressionPropertyKey_AllowFrameReordering, value: kCFBooleanFalse)
        VTSessionSetProperty(session, key: kVTCompressionPropertyKey_AverageBitRate, value: bitrate as CFNumber)
        VTSessionSetProperty(session, key: kVTCompressionPropertyKey_ExpectedFrameRate, value: fps as CFNumber)
        VTSessionSetProperty(session, key: kVTCompressionPropertyKey_MaxKeyFrameInterval, value: fps as CFNumber)
        VTSessionSetProperty(session, key: kVTCompressionPropertyKey_ProfileLevel,
                             value: useHevc ? kVTProfileLevel_HEVC_Main_AutoLevel : kVTProfileLevel_H264_High_AutoLevel)
        VTCompressionSessionPrepareToEncodeFrames(session)
        self.session = session
    }

    func encode(pixelBuffer: CVPixelBuffer, pts: CMTime, forceKeyframe: Bool = false) {
        guard let session = session else { return }
        let props: CFDictionary? = forceKeyframe
            ? ([kVTEncodeFrameOptionKey_ForceKeyFrame: kCFBooleanTrue] as CFDictionary)
            : nil
        VTCompressionSessionEncodeFrame(session, imageBuffer: pixelBuffer, presentationTimeStamp: pts, duration: .invalid, frameProperties: props, sourceFrameRefcon: nil, infoFlagsOut: nil)
    }

    private func handleEncodedBuffer(_ sampleBuffer: CMSampleBuffer) {
        let attachments = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, createIfNecessary: false) as? [[CFString: Any]]
        let isKeyframe = !(attachments?.first?[kCMSampleAttachmentKey_NotSync] as? Bool ?? false)

        var annexB = Data()
        let startCode: [UInt8] = [0x00, 0x00, 0x00, 0x01]

        if isKeyframe, let fmt = CMSampleBufferGetFormatDescription(sampleBuffer) {
            let paramCount = useHevc ? 3 : 2
            for i in 0..<paramCount {
                var ptr: UnsafePointer<UInt8>?
                var len: Int = 0
                let res: OSStatus = useHevc
                    ? CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(fmt, parameterSetIndex: i, parameterSetPointerOut: &ptr, parameterSetSizeOut: &len, parameterSetCountOut: nil, nalUnitHeaderLengthOut: nil)
                    : CMVideoFormatDescriptionGetH264ParameterSetAtIndex(fmt, parameterSetIndex: i, parameterSetPointerOut: &ptr, parameterSetSizeOut: &len, parameterSetCountOut: nil, nalUnitHeaderLengthOut: nil)
                if res == noErr, let ptr = ptr, len > 0 {
                    annexB.append(contentsOf: startCode)
                    annexB.append(ptr, count: len)
                }
            }
        }

        if let dataBuf = CMSampleBufferGetDataBuffer(sampleBuffer) {
            var totalLen = 0
            var rawPtr: UnsafeMutablePointer<Int8>?
            CMBlockBufferGetDataPointer(dataBuf, atOffset: 0, lengthAtOffsetOut: nil, totalLengthOut: &totalLen, dataPointerOut: &rawPtr)
            if let rawPtr = rawPtr {
                var offset = 0
                while offset + 4 <= totalLen {
                    var nalLen: UInt32 = 0
                    memcpy(&nalLen, rawPtr.advanced(by: offset), 4)
                    nalLen = UInt32(bigEndian: nalLen)
                    offset += 4
                    if offset + Int(nalLen) <= totalLen {
                        annexB.append(contentsOf: startCode)
                        annexB.append(UnsafeRawPointer(rawPtr.advanced(by: offset)).assumingMemoryBound(to: UInt8.self), count: Int(nalLen))
                    }
                    offset += Int(nalLen)
                }
            }
        }

        if !annexB.isEmpty {
            let ptsUs = UInt64(CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sampleBuffer)) * 1_000_000.0)
            onEncodedNAL?(annexB, isKeyframe, useHevc, ptsUs)
        }
    }
}
