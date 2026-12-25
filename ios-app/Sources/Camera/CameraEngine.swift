import AVFoundation
import CoreVideo
import Vision
import UIKit

final class CameraEngine: NSObject, ObservableObject, AVCaptureVideoDataOutputSampleBufferDelegate {
    let session = AVCaptureSession()
    @Published var activeLens: CameraLensKind = .wide
    @Published var iso: Float = 400
    @Published var wbKelvin: Float = 4800
    @Published var focusDist: Float = 0.5
    @Published var zoomFactor: CGFloat = 1.0
    @Published var is1080p: Bool = true
    @Published var fps: Int = 30
    @Published var useHevc: Bool = false
    @Published var torchEnabled: Bool = false
    @Published var videoPaused: Bool = false

    private var activeDevice: AVCaptureDevice?
    private var encoder: VideoEncoder?
    private let videoQueue = DispatchQueue(label: "studiocam.video", qos: .userInteractive)
    private var onNALCallback: ((Data, Bool, Bool, UInt64) -> Void)?
    private var onFaceCallback: ((CGRect, Float) -> Void)?
    private var frameCounter: Int = 0
    private var forceNextKeyframe = false

    func start(onNAL: @escaping (Data, Bool, Bool, UInt64) -> Void, onFaceDetected: @escaping (CGRect, Float) -> Void) {
        self.onNALCallback = onNAL
        self.onFaceCallback = onFaceDetected
        rebuildEncoder()

        session.beginConfiguration()
        // CRITICAL: Never let AVCaptureSession touch AVAudioSession so IFB/Walkie-Talkie never drops frames
        session.automaticallyConfiguresApplicationAudioSession = false
        session.sessionPreset = is1080p ? .hd1920x1080 : .hd1280x720
        configureDeviceInput(for: activeLens)

        let out = AVCaptureVideoDataOutput()
        out.videoSettings = [kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_420YpCbCr8BiPlanarFullRange]
        out.alwaysDiscardsLateVideoFrames = true
        out.setSampleBufferDelegate(self, queue: videoQueue)
        if session.canAddOutput(out) { session.addOutput(out) }
        session.commitConfiguration()

        DispatchQueue.global(qos: .userInitiated).async {
            if !self.videoPaused { self.session.startRunning() }
        }
    }

    private func rebuildEncoder() {
        let w: Int32 = is1080p ? 1920 : 1280
        let h: Int32 = is1080p ? 1080 : 720
        let br = is1080p ? 12_000_000 : 6_000_000
        let enc = VideoEncoder(width: w, height: h, fps: fps, bitrate: br, useHevc: useHevc)
        enc.onEncodedNAL = onNALCallback
        self.encoder = enc
    }

    func setFormat(is1080p: Bool, fps: Int, useHevc: Bool) {
        DispatchQueue.main.async {
            self.is1080p = is1080p
            self.fps = fps
            self.useHevc = useHevc
        }
        videoQueue.async {
            self.session.beginConfiguration()
            self.session.sessionPreset = is1080p ? .hd1920x1080 : .hd1280x720
            if let dev = self.activeDevice {
                try? dev.lockForConfiguration()
                let dur = CMTime(value: 1, timescale: CMTimeScale(fps))
                dev.activeVideoMinFrameDuration = dur
                dev.activeVideoMaxFrameDuration = dur
                dev.unlockForConfiguration()
            }
            self.session.commitConfiguration()
            self.rebuildEncoder()
            self.forceNextKeyframe = true
        }
    }

    func switchLens(_ lens: CameraLensKind) {
        DispatchQueue.main.async { self.activeLens = lens }
        videoQueue.async {
            self.session.beginConfiguration()
            self.configureDeviceInput(for: lens)
            self.session.commitConfiguration()
        }
    }

    private func configureDeviceInput(for lens: CameraLensKind) {
        for input in session.inputs { session.removeInput(input) }
        let devType: AVCaptureDevice.DeviceType
        let pos: AVCaptureDevice.Position = .back
        switch lens {
        case .ultraWide: devType = .builtInUltraWideCamera
        case .wide:      devType = .builtInWideAngleCamera
        case .telephoto: devType = .builtInTelephotoCamera
        }
        guard let dev = AVCaptureDevice.default(devType, for: .video, position: pos)
                ?? AVCaptureDevice.default(.builtInWideAngleCamera, for: .video, position: .back) else { return }
        if let input = try? AVCaptureDeviceInput(device: dev), session.canAddInput(input) {
            session.addInput(input)
            self.activeDevice = dev
        }
    }

    func toggleTorch() {
        guard let dev = activeDevice, dev.hasTorch, !videoPaused else { return }
        let next = !torchEnabled
        try? dev.lockForConfiguration()
        dev.torchMode = next ? .on : .off
        dev.unlockForConfiguration()
        DispatchQueue.main.async { self.torchEnabled = next }
    }

    func focusAtNormalizedPoint(_ pt: CGPoint) {
        guard let dev = activeDevice, !videoPaused else { return }
        try? dev.lockForConfiguration()
        if dev.isFocusPointOfInterestSupported {
            dev.focusPointOfInterest = pt
            dev.focusMode = .continuousAutoFocus
        }
        if dev.isExposurePointOfInterestSupported {
            dev.exposurePointOfInterest = pt
            dev.exposureMode = .continuousAutoExposure
        }
        dev.unlockForConfiguration()
    }

    func resetToAuto() {
        guard let dev = activeDevice else { return }
        try? dev.lockForConfiguration()
        if dev.isExposureModeSupported(.continuousAutoExposure) { dev.exposureMode = .continuousAutoExposure }
        if dev.isFocusModeSupported(.continuousAutoFocus) { dev.focusMode = .continuousAutoFocus }
        if dev.isWhiteBalanceModeSupported(.continuousAutoWhiteBalance) { dev.whiteBalanceMode = .continuousAutoWhiteBalance }
        dev.videoZoomFactor = 1.0
        dev.unlockForConfiguration()
        DispatchQueue.main.async { self.zoomFactor = 1.0 }
    }

    func setManualISO(_ value: Float, shutterSeconds: Double = 1.0 / 60.0) {
        guard let dev = activeDevice else { return }
        try? dev.lockForConfiguration()
        let clamped = max(dev.activeFormat.minISO, min(dev.activeFormat.maxISO, value))
        let dur = CMTimeMakeWithSeconds(shutterSeconds, preferredTimescale: 1_000_000_000)
        dev.setExposureModeCustom(duration: dur, iso: clamped)
        dev.unlockForConfiguration()
        DispatchQueue.main.async { self.iso = clamped }
    }

    func setManualWhiteBalance(kelvin: Float, tint: Float = 0) {
        guard let dev = activeDevice else { return }
        try? dev.lockForConfiguration()
        let tt = AVCaptureDevice.WhiteBalanceTemperatureAndTintValues(temperature: kelvin, tint: tint)
        var gains = dev.deviceWhiteBalanceGains(for: tt)
        let maxG = dev.maxWhiteBalanceGain
        gains.redGain = max(1, min(maxG, gains.redGain))
        gains.greenGain = max(1, min(maxG, gains.greenGain))
        gains.blueGain = max(1, min(maxG, gains.blueGain))
        dev.setWhiteBalanceModeLocked(with: gains)
        dev.unlockForConfiguration()
        DispatchQueue.main.async { self.wbKelvin = kelvin }
    }

    func setManualFocus(_ dist: Float) {
        guard let dev = activeDevice, dev.isLockingFocusWithCustomLensPositionSupported else { return }
        try? dev.lockForConfiguration()
        let clamped = max(0, min(1, dist))
        dev.setFocusModeLocked(lensPosition: clamped)
        dev.unlockForConfiguration()
        DispatchQueue.main.async { self.focusDist = clamped }
    }

    func setZoom(_ factor: CGFloat) {
        guard let dev = activeDevice else { return }
        try? dev.lockForConfiguration()
        let clamped = max(1.0, min(min(8.0, dev.activeFormat.videoMaxZoomFactor), factor))
        dev.videoZoomFactor = clamped
        dev.unlockForConfiguration()
        DispatchQueue.main.async { self.zoomFactor = clamped }
    }

    func setVideoPaused(_ paused: Bool) {
        DispatchQueue.main.async {
            self.videoPaused = paused
            if paused { self.torchEnabled = false }
        }
        videoQueue.async {
            if paused {
                if let dev = self.activeDevice, dev.hasTorch, dev.torchMode == .on {
                    try? dev.lockForConfiguration()
                    dev.torchMode = .off
                    dev.unlockForConfiguration()
                }
                if self.session.isRunning { self.session.stopRunning() }
            } else {
                if !self.session.isRunning { self.session.startRunning() }
                self.forceNextKeyframe = true
            }
        }
    }

    func requestSyncFrame() {
        forceNextKeyframe = true
    }

    func applyRemoteCommand(_ cmd: CamSetCommand) {
        if let lensStr = cmd.lens, lensStr != "front", let l = CameraLensKind(rawValue: lensStr) { switchLens(l) }
        if let i = cmd.iso { setManualISO(Float(i), shutterSeconds: (cmd.shutterNs ?? 16_666_667) / 1_000_000_000.0) }
        if let k = cmd.wbKelvin { setManualWhiteBalance(kelvin: Float(k)) }
        if let f = cmd.focusDist { setManualFocus(Float(f)) }
        if let z = cmd.zoom { setZoom(CGFloat(z)) }
    }

    func captureOutput(_ output: AVCaptureOutput, didOutput sampleBuffer: CMSampleBuffer, from connection: AVCaptureConnection) {
        if videoPaused { return }
        guard let pb = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }
        let pts = CMSampleBufferGetPresentationTimeStamp(sampleBuffer)
        let forceKey = forceNextKeyframe
        if forceKey { forceNextKeyframe = false }
        encoder?.encode(pixelBuffer: pb, pts: pts, forceKeyframe: forceKey)

        frameCounter += 1
        if frameCounter % 3 == 0 {
            let req = VNDetectFaceRectanglesRequest { [weak self] request, _ in
                if let face = (request.results as? [VNFaceObservation])?.first {
                    let b = face.boundingBox
                    let rect = CGRect(x: b.origin.x, y: 1.0 - b.origin.y - b.height, width: b.width, height: b.height)
                    self?.onFaceCallback?(rect, face.confidence)
                }
            }
            try? VNImageRequestHandler(cvPixelBuffer: pb, options: [:]).perform([req])
        }
    }
}
