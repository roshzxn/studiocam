package com.studiocam.android.camera

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Rect
import android.hardware.camera2.*
import android.hardware.camera2.params.MeteringRectangle
import android.hardware.camera2.params.RggbChannelVector
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.media.MediaRecorder
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import android.util.Range
import android.view.Surface
import org.json.JSONObject
import java.nio.ByteBuffer
import kotlin.math.max
import kotlin.math.min

class Camera2Engine(private val context: Context) {
    companion object {
        private const val TAG = "StudioCamCamera2"
    }

    private val camMgr = context.getSystemService(Context.CAMERA_SERVICE) as CameraManager
    private var bgThread: HandlerThread? = null
    private var bgHandler: Handler? = null
    private var cameraDevice: CameraDevice? = null
    private var captureSession: CameraCaptureSession? = null
    private var previewSurface: Surface? = null
    private var codec: MediaCodec? = null
    private var codecSurface: Surface? = null
    private var requestBuilder: CaptureRequest.Builder? = null
    private var activeArray: Rect? = null
    private var activeChars: CameraCharacteristics? = null

    @Volatile private var started = false
    @Volatile var camAudioEnabled = false
    @Volatile var videoPaused = false
        private set
    var currentWidth = 1920
        private set
    var currentHeight = 1080
        private set
    var currentFps = 30
        private set
    var useHevc = false
        private set
    var currentBitrateMbps = 12
        private set
    var aeAfLocked = false
        private set
    var exposureComp = 0
        private set
    var maxZoomRatio: Float = 6.0f
        private set
    var zoomRatio: Float = 1.0f
        private set
    var torchEnabled: Boolean = false
        private set

    var onEncodedNAL: ((ByteArray, Boolean, Boolean, Long) -> Unit)? = null
    var onCamAudioPcm: ((ByteArray, Long) -> Unit)? = null
    var onMicLevel: ((Float) -> Unit)? = null
    var onFaceMeta: ((Float, Float, Float, Float, Float, Long) -> Unit)? = null
    var onStatus: ((String) -> Unit)? = null
    var onStats: ((fps: Int, kbps: Int) -> Unit)? = null

    private var micThread: Thread? = null

    private var statsFrames = 0
    private var statsBytes = 0L
    private var statsLastMs = System.currentTimeMillis()

    private var currentLens = "wide"
    private var manualIso: Int? = null
    private var manualExposureNs: Long? = null
    private var manualFocusDist: Float? = null
    private var manualWbKelvin: Int? = null
    private var hasFlashUnit: Boolean = false
    @Volatile private var cachedConfigNal: ByteArray? = null

    fun start(previewSurface: Surface, width: Int = currentWidth, height: Int = currentHeight, fps: Int = currentFps, hevc: Boolean = useHevc, bitrateMbps: Int = currentBitrateMbps) {
        if (started && this.previewSurface === previewSurface && currentWidth == width && currentHeight == height && currentFps == fps && useHevc == hevc && currentBitrateMbps == bitrateMbps && (videoPaused || cameraDevice != null)) return
        stop()
        started = true
        videoPaused = false
        currentWidth = width
        currentHeight = height
        currentFps = fps
        useHevc = hevc
        currentBitrateMbps = bitrateMbps.coerceIn(4, 24)
        cachedConfigNal = null
        this.previewSurface = previewSurface
        bgThread = HandlerThread("StudioCamCamera2").also { it.start() }
        bgHandler = Handler(bgThread!!.looper)
        restartCameraPipeline(previewSurface)
        startCamMicLoop()
    }

    private fun restartCameraPipeline(surf: Surface) {
        val bitrate = currentBitrateMbps * 1_000_000
        cachedConfigNal = null
        setupMediaCodec(currentWidth, currentHeight, currentFps, bitrate = bitrate, hevc = useHevc)
        openLens(currentLens)
    }

    private fun stopCameraPipelineOnly() {
        torchEnabled = false
        try { captureSession?.close() } catch (_: Exception) {}
        captureSession = null
        try { cameraDevice?.close() } catch (_: Exception) {}
        cameraDevice = null
        requestBuilder = null
        try { codec?.stop(); codec?.release() } catch (_: Exception) {}
        codec = null
        codecSurface = null
    }

    fun setResolution(width: Int, height: Int) {
        val surf = previewSurface ?: return
        if (width == currentWidth && height == currentHeight) return
        start(surf, width, height, currentFps, useHevc, currentBitrateMbps)
    }

    fun setCodecAndFps(hevc: Boolean, fps: Int) {
        val surf = previewSurface ?: return
        if (hevc == useHevc && fps == currentFps) return
        start(surf, currentWidth, currentHeight, fps, hevc, currentBitrateMbps)
    }

    fun setBitrateMbps(mbps: Int) {
        val surf = previewSurface ?: return
        val next = mbps.coerceIn(4, 24)
        if (next == currentBitrateMbps) return
        start(surf, currentWidth, currentHeight, currentFps, useHevc, next)
    }

    fun setAeAfLocked(locked: Boolean) {
        aeAfLocked = locked
        applyControlsAndRepeat()
    }

    fun adjustExposureSteps(delta: Int): String {
        val range = activeChars?.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_RANGE)
        if (range != null) {
            exposureComp = (exposureComp + delta).coerceIn(range.lower, range.upper)
            applyControlsAndRepeat()
        }
        return getExposureLabel()
    }

    fun getExposureLabel(): String {
        val step = activeChars?.get(CameraCharacteristics.CONTROL_AE_COMPENSATION_STEP)?.toFloat() ?: 0.333f
        val ev = exposureComp * step
        return String.format("EV %+.1f", ev)
    }

    @SuppressLint("MissingPermission")
    private fun startCamMicLoop() {
        micThread = Thread {
            try {
                val minBuf = AudioRecord.getMinBufferSize(
                    48000, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT
                )
                val rec = AudioRecord(
                    MediaRecorder.AudioSource.MIC,
                    48000,
                    AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_16BIT,
                    minBuf.coerceAtLeast(3840)
                )
                if (rec.state != AudioRecord.STATE_INITIALIZED) {
                    Log.e(TAG, "Camera mic AudioRecord failed to initialize")
                    rec.release()
                    return@Thread
                }
                val buf = ByteArray(1920) // 20 ms @ 48 kHz mono 16-bit
                rec.startRecording()
                Log.i(TAG, "Camera mic started @ 48kHz mono PCM16")
                while (started) {
                    val n = rec.read(buf, 0, buf.size)
                    if (n > 0) {
                        var sumSq = 0.0
                        val samples = n / 2
                        for (i in 0 until samples) {
                            val s = ((buf[i * 2 + 1].toInt() shl 8) or (buf[i * 2].toInt() and 0xFF)).toShort().toDouble()
                            sumSq += s * s
                        }
                        val rms = if (samples > 0) kotlin.math.sqrt(sumSq / samples) / 32768.0 else 0.0
                        val level = (rms * 4.5).toFloat().coerceIn(0f, 1f)
                        onMicLevel?.invoke(if (camAudioEnabled && !videoPaused) level else 0f)
                        if (camAudioEnabled && !videoPaused) {
                            onCamAudioPcm?.invoke(buf.copyOf(n), System.nanoTime() / 1000L)
                        }
                    }
                }
                rec.stop()
                rec.release()
            } catch (e: Exception) {
                Log.w(TAG, "Camera mic capture error", e)
            }
        }.also { it.start() }
    }

    fun stop() {
        started = false
        try { micThread?.join(300) } catch (_: Exception) {}
        micThread = null
        stopCameraPipelineOnly()
        bgThread?.quitSafely()
        bgThread = null
        bgHandler = null
    }

    private fun setupMediaCodec(width: Int, height: Int, fps: Int, bitrate: Int, hevc: Boolean) {
        val mime = if (hevc) MediaFormat.MIMETYPE_VIDEO_HEVC else MediaFormat.MIMETYPE_VIDEO_AVC
        try {
            val fmt = MediaFormat.createVideoFormat(mime, width, height).apply {
                setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface)
                setInteger(MediaFormat.KEY_BIT_RATE, bitrate)
                setInteger(MediaFormat.KEY_FRAME_RATE, fps)
                setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1)
                setInteger(MediaFormat.KEY_PRIORITY, 0)
            }
            val mc = MediaCodec.createEncoderByType(mime)
            mc.setCallback(object : MediaCodec.Callback() {
                override fun onInputBufferAvailable(codec: MediaCodec, index: Int) {}
                override fun onOutputBufferAvailable(codec: MediaCodec, index: Int, info: MediaCodec.BufferInfo) {
                    try {
                        val buf: ByteBuffer = codec.getOutputBuffer(index) ?: return
                        if (info.size > 0 && !videoPaused) {
                            val bytes = ByteArray(info.size)
                            buf.position(info.offset)
                            buf.get(bytes)
                            val isConfig = (info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0
                            val isKey = (info.flags and MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0
                            if (isConfig) cachedConfigNal = bytes
                            val tsUs = System.nanoTime() / 1000L
                            if (isKey && cachedConfigNal != null) {
                                onEncodedNAL?.invoke(cachedConfigNal!! + bytes, true, hevc, tsUs)
                            } else {
                                onEncodedNAL?.invoke(bytes, isKey || isConfig, hevc, tsUs)
                            }
                            statsFrames++
                            statsBytes += bytes.size
                            val now = System.currentTimeMillis()
                            if (now - statsLastMs >= 1000L) {
                                val dt = (now - statsLastMs).coerceAtLeast(1L)
                                val fpsOut = ((statsFrames * 1000L) / dt).toInt()
                                val kbpsOut = ((statsBytes * 8L) / dt).toInt()
                                statsFrames = 0
                                statsBytes = 0L
                                statsLastMs = now
                                onStats?.invoke(fpsOut, kbpsOut)
                            }
                        }
                        codec.releaseOutputBuffer(index, false)
                    } catch (e: Exception) {
                        Log.e(TAG, "Encoder output err", e)
                    }
                }
                override fun onError(codec: MediaCodec, e: MediaCodec.CodecException) {
                    Log.e(TAG, "MediaCodec error: ${e.message}")
                }
                override fun onOutputFormatChanged(codec: MediaCodec, format: MediaFormat) {}
            }, bgHandler)
            mc.configure(fmt, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            codecSurface = mc.createInputSurface()
            mc.start()
            codec = mc
            Log.i(TAG, "MediaCodec ${if (hevc) "HEVC" else "AVC"} configured ${width}x${height}@${fps}")
        } catch (e: Exception) {
            if (hevc) {
                Log.w(TAG, "HEVC encoder failed, falling back to AVC", e)
                useHevc = false
                setupMediaCodec(width, height, fps, bitrate, false)
                return
            }
            Log.e(TAG, "Failed to setup MediaCodec, falling back to preview-only", e)
            codec = null
            codecSurface = null
        }
    }

    @SuppressLint("MissingPermission")
    fun openLens(lensKind: String) {
        currentLens = lensKind
        if (videoPaused) return
        val camId = pickCameraId(lensKind) ?: return
        val chars = camMgr.getCameraCharacteristics(camId)
        activeChars = chars
        activeArray = chars.get(CameraCharacteristics.SENSOR_INFO_ACTIVE_ARRAY_SIZE)
        hasFlashUnit = chars.get(CameraCharacteristics.FLASH_INFO_AVAILABLE) == true
        torchEnabled = false

        maxZoomRatio = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            chars.get(CameraCharacteristics.CONTROL_ZOOM_RATIO_RANGE)?.upper ?: 6.0f
        } else {
            chars.get(CameraCharacteristics.SCALER_AVAILABLE_MAX_DIGITAL_ZOOM) ?: 4.0f
        }.coerceIn(1.5f, 10.0f)
        zoomRatio = 1.0f

        try { captureSession?.close() } catch (_: Exception) {}
        captureSession = null
        try { cameraDevice?.close() } catch (_: Exception) {}
        cameraDevice = null

        camMgr.openCamera(camId, object : CameraDevice.StateCallback() {
            override fun onOpened(dev: CameraDevice) {
                cameraDevice = dev
                startCaptureSession(dev, includeEncoder = (codecSurface != null))
            }
            override fun onDisconnected(dev: CameraDevice) {
                dev.close()
                scheduleReopen()
            }
            override fun onError(dev: CameraDevice, error: Int) {
                Log.e(TAG, "Camera error=$error, retrying...")
                dev.close()
                scheduleReopen()
            }
        }, bgHandler)
    }

    private fun scheduleReopen() {
        if (!started) return
        bgHandler?.postDelayed({
            if (started) openLens(currentLens)
        }, 700L)
    }

    private fun pickCameraId(lensKind: String): String? {
        val wantFacing = if (lensKind == "front") {
            CameraCharacteristics.LENS_FACING_FRONT
        } else {
            CameraCharacteristics.LENS_FACING_BACK
        }
        val candidates = camMgr.cameraIdList.filter { id ->
            camMgr.getCameraCharacteristics(id).get(CameraCharacteristics.LENS_FACING) == wantFacing
        }
        if (candidates.isEmpty()) return camMgr.cameraIdList.firstOrNull()
        val sorted = candidates.sortedBy { id ->
            camMgr.getCameraCharacteristics(id)
                .get(CameraCharacteristics.LENS_INFO_AVAILABLE_FOCAL_LENGTHS)?.firstOrNull() ?: 4.0f
        }
        return when (lensKind) {
            "ultra_wide" -> sorted.first()
            "telephoto" -> sorted.last()
            else -> sorted[sorted.size / 2]
        }
    }

    private fun startCaptureSession(dev: CameraDevice, includeEncoder: Boolean) {
        val targets = mutableListOf<Surface>()
        previewSurface?.takeIf { it.isValid }?.let { targets.add(it) }
        if (includeEncoder) codecSurface?.takeIf { it.isValid }?.let { targets.add(it) }
        if (targets.isEmpty()) return

        val template = if (includeEncoder && codecSurface != null) CameraDevice.TEMPLATE_RECORD else CameraDevice.TEMPLATE_PREVIEW
        val b = dev.createCaptureRequest(template).apply {
            targets.forEach { addTarget(it) }
            set(CaptureRequest.CONTROL_MODE, CaptureRequest.CONTROL_MODE_AUTO)
            set(CaptureRequest.CONTROL_AE_MODE, CaptureRequest.CONTROL_AE_MODE_ON)
            set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_VIDEO)
            set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, Range(currentFps, currentFps))
            set(CaptureRequest.STATISTICS_FACE_DETECT_MODE, CaptureRequest.STATISTICS_FACE_DETECT_MODE_SIMPLE)
        }
        requestBuilder = b
        @Suppress("DEPRECATION")
        dev.createCaptureSession(targets, object : CameraCaptureSession.StateCallback() {
            override fun onConfigured(session: CameraCaptureSession) {
                captureSession = session
                onStatus?.invoke("Camera Live ($currentLens)")
                applyControlsAndRepeat()
            }
            override fun onConfigureFailed(session: CameraCaptureSession) {
                if (includeEncoder) startCaptureSession(dev, includeEncoder = false)
            }
        }, bgHandler)
    }

    fun setZoom(ratio: Float): Float {
        zoomRatio = ratio.coerceIn(1.0f, maxZoomRatio)
        if (!videoPaused) applyControlsAndRepeat()
        return zoomRatio
    }

    fun toggleTorch(): Boolean {
        if (!hasFlashUnit || videoPaused) return false
        torchEnabled = !torchEnabled
        applyControlsAndRepeat()
        return torchEnabled
    }

    fun triggerTapToFocus(normX: Float, normY: Float) {
        if (videoPaused) return
        val session = captureSession ?: return
        val b = requestBuilder ?: return
        val arr = activeArray ?: return
        val maxAfRegions = activeChars?.get(CameraCharacteristics.CONTROL_MAX_REGIONS_AF) ?: 0
        val maxAeRegions = activeChars?.get(CameraCharacteristics.CONTROL_MAX_REGIONS_AE) ?: 0

        manualFocusDist = null
        val nx = normX.coerceIn(0.05f, 0.95f)
        val ny = normY.coerceIn(0.05f, 0.95f)
        val cx = arr.left + (nx * arr.width()).toInt()
        val cy = arr.top + (ny * arr.height()).toInt()
        val halfW = (arr.width() * 0.08f).toInt()
        val halfH = (arr.height() * 0.08f).toInt()
        val rect = Rect(
            max(arr.left, cx - halfW),
            max(arr.top, cy - halfH),
            min(arr.right, cx + halfW),
            min(arr.bottom, cy + halfH)
        )
        val region = arrayOf(MeteringRectangle(rect, MeteringRectangle.METERING_WEIGHT_MAX))

        bgHandler?.post {
            try {
                b.set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_AUTO)
                if (maxAfRegions > 0) b.set(CaptureRequest.CONTROL_AF_REGIONS, region)
                if (maxAeRegions > 0) b.set(CaptureRequest.CONTROL_AE_REGIONS, region)

                b.set(CaptureRequest.CONTROL_AF_TRIGGER, CameraMetadata.CONTROL_AF_TRIGGER_CANCEL)
                session.capture(b.build(), null, bgHandler)

                b.set(CaptureRequest.CONTROL_AF_TRIGGER, CameraMetadata.CONTROL_AF_TRIGGER_START)
                session.capture(b.build(), null, bgHandler)

                b.set(CaptureRequest.CONTROL_AF_TRIGGER, CameraMetadata.CONTROL_AF_TRIGGER_IDLE)
                session.setRepeatingRequest(b.build(), null, bgHandler)
            } catch (e: Exception) {
                Log.w(TAG, "Tap-to-focus error", e)
            }
        }
    }

    fun setVideoPaused(paused: Boolean) {
        if (videoPaused == paused) return
        videoPaused = paused
        if (paused) {
            stopCameraPipelineOnly()
            onStatus?.invoke("Camera Off (Paused)")
            Log.i(TAG, "Camera hardware powered OFF (Paused)")
        } else {
            val surf = previewSurface
            if (started && surf != null && surf.isValid) {
                restartCameraPipeline(surf)
                requestSyncFrame()
                Log.i(TAG, "Camera hardware restarted ON (Resumed)")
            }
        }
    }

    fun requestSyncFrame() {
        try {
            val params = Bundle().apply { putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0) }
            codec?.setParameters(params)
        } catch (_: Exception) {}
    }

    fun resetToAuto() {
        manualIso = null
        manualExposureNs = null
        manualFocusDist = null
        manualWbKelvin = null
        aeAfLocked = false
        exposureComp = 0
        zoomRatio = 1.0f
        torchEnabled = false
        requestBuilder?.apply {
            set(CaptureRequest.CONTROL_MODE, CaptureRequest.CONTROL_MODE_AUTO)
            set(CaptureRequest.CONTROL_AE_MODE, CaptureRequest.CONTROL_AE_MODE_ON)
            set(CaptureRequest.CONTROL_AE_LOCK, false)
            set(CaptureRequest.CONTROL_AE_EXPOSURE_COMPENSATION, 0)
            set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_VIDEO)
            set(CaptureRequest.CONTROL_AWB_MODE, CaptureRequest.CONTROL_AWB_MODE_AUTO)
            set(CaptureRequest.CONTROL_AWB_LOCK, false)
            set(CaptureRequest.FLASH_MODE, CaptureRequest.FLASH_MODE_OFF)
        }
        applyControlsAndRepeat()
    }

    fun applyRemoteCommand(cmd: JSONObject) {
        if (cmd.has("lens")) {
            val l = cmd.optString("lens")
            if (l.isNotEmpty() && l != currentLens) {
                openLens(l)
                return
            }
        }
        if (cmd.has("iso")) manualIso = cmd.optInt("iso")
        if (cmd.has("shutterNs")) manualExposureNs = cmd.optLong("shutterNs")
        if (cmd.has("focusDist")) manualFocusDist = cmd.optDouble("focusDist").toFloat()
        if (cmd.has("wbKelvin")) manualWbKelvin = cmd.optInt("wbKelvin")
        if (cmd.has("zoom")) zoomRatio = cmd.optDouble("zoom", 1.0).toFloat().coerceIn(1.0f, maxZoomRatio)
        applyControlsAndRepeat()
    }

    private fun applyControlsAndRepeat() {
        val session = captureSession ?: return
        val b = requestBuilder ?: return

        if (manualIso != null || manualExposureNs != null) {
            b.set(CaptureRequest.CONTROL_AE_MODE, CaptureRequest.CONTROL_AE_MODE_OFF)
            manualIso?.let { b.set(CaptureRequest.SENSOR_SENSITIVITY, it) }
            b.set(CaptureRequest.SENSOR_EXPOSURE_TIME, manualExposureNs ?: 16_666_667L)
        } else {
            b.set(CaptureRequest.CONTROL_AE_MODE, CaptureRequest.CONTROL_AE_MODE_ON)
            b.set(CaptureRequest.CONTROL_AE_LOCK, aeAfLocked)
            b.set(CaptureRequest.CONTROL_AE_EXPOSURE_COMPENSATION, exposureComp)
        }
        if (manualFocusDist != null) {
            b.set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_OFF)
            b.set(CaptureRequest.LENS_FOCUS_DISTANCE, max(0f, min(10f, manualFocusDist!! * 10f)))
        }
        b.set(CaptureRequest.CONTROL_AWB_LOCK, aeAfLocked)
        manualWbKelvin?.let { k ->
            b.set(CaptureRequest.CONTROL_AWB_MODE, CaptureRequest.CONTROL_AWB_MODE_OFF)
            b.set(CaptureRequest.COLOR_CORRECTION_MODE, CaptureRequest.COLOR_CORRECTION_MODE_TRANSFORM_MATRIX)
            val norm = (k - 2000f) / 6000f
            val r = 1.2f + norm * 0.9f
            val bl = 2.1f - norm * 0.9f
            b.set(CaptureRequest.COLOR_CORRECTION_GAINS, RggbChannelVector(r, 1.0f, 1.0f, bl))
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            b.set(CaptureRequest.CONTROL_ZOOM_RATIO, zoomRatio.coerceIn(1.0f, maxZoomRatio))
        } else if (activeArray != null) {
            val arr = activeArray!!
            val cw = (arr.width() / zoomRatio).toInt()
            val ch = (arr.height() / zoomRatio).toInt()
            val dx = (arr.width() - cw) / 2
            val dy = (arr.height() - ch) / 2
            b.set(CaptureRequest.SCALER_CROP_REGION, Rect(arr.left + dx, arr.top + dy, arr.right - dx, arr.bottom - dy))
        }
        if (hasFlashUnit) {
            b.set(CaptureRequest.FLASH_MODE, if (torchEnabled) CaptureRequest.FLASH_MODE_TORCH else CaptureRequest.FLASH_MODE_OFF)
        }

        try {
            session.setRepeatingRequest(b.build(), object : CameraCaptureSession.CaptureCallback() {
                override fun onCaptureCompleted(s: CameraCaptureSession, req: CaptureRequest, res: TotalCaptureResult) {
                    val faces = res.get(CaptureResult.STATISTICS_FACES)
                    val arr = activeArray
                    if (!faces.isNullOrEmpty() && arr != null && arr.width() > 0 && arr.height() > 0) {
                        val r = faces[0].bounds
                        val x = (r.left - arr.left).toFloat() / arr.width()
                        val y = (r.top - arr.top).toFloat() / arr.height()
                        val w = r.width().toFloat() / arr.width()
                        val h = r.height().toFloat() / arr.height()
                        onFaceMeta?.invoke(x, y, w, h, 0.9f, System.nanoTime() / 1000L)
                    }
                }
            }, bgHandler)
        } catch (e: Exception) {
            Log.e(TAG, "setRepeatingRequest failed", e)
        }
    }
}
