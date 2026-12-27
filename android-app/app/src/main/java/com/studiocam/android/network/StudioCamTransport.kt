package com.studiocam.android.network

import android.os.Build
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject
import java.io.BufferedReader
import java.io.InputStreamReader
import java.io.OutputStream
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.ServerSocket
import java.net.Socket
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger

object ProtoFraming {
    const val PKT_VIDEO_NAL: Byte = 1
    const val PKT_AUDIO_CAM: Byte = 2
    const val PKT_INTERCOM_OPUS: Byte = 3
    const val PKT_META_FACE: Byte = 4
    const val PKT_KEEPALIVE: Byte = 6
    const val PKT_DEVICE_ID: Byte = 7
    const val FLAG_H264: Byte = 0x01
    const val FLAG_HEVC: Byte = 0x02
    const val FLAG_KEYFRAME: Byte = 0x10

    fun packMediaFrame(type: Byte, flags: Byte, tsUs: Long, payload: ByteArray): ByteArray {
        val buf = ByteBuffer.allocate(16 + payload.size).order(ByteOrder.BIG_ENDIAN)
        buf.put('S'.code.toByte())
        buf.put('C'.code.toByte())
        buf.put(type)
        buf.put(flags)
        buf.putLong(tsUs)
        buf.putInt(payload.size)
        buf.put(payload)
        return buf.array()
    }

    fun packFaceMeta(x: Float, y: Float, w: Float, h: Float, conf: Float): ByteArray {
        val buf = ByteBuffer.allocate(20).order(ByteOrder.BIG_ENDIAN)
        buf.putFloat(x)
        buf.putFloat(y)
        buf.putFloat(w)
        buf.putFloat(h)
        buf.putFloat(conf)
        return buf.array()
    }

    fun packIntercomUdp(
        pttActive: Boolean,
        isDirector: Boolean,
        srcCamId: Int,
        targetCamId: Int,
        seq: Int,
        opus: ByteArray
    ): ByteArray {
        var flags = 0
        if (pttActive) flags = flags or 0x01
        if (isDirector) flags = flags or 0x02
        val buf = ByteBuffer.allocate(18 + opus.size).order(ByteOrder.BIG_ENDIAN)
        buf.put('S'.code.toByte())
        buf.put('I'.code.toByte())
        buf.put(2.toByte())
        buf.put(flags.toByte())
        buf.putInt(srcCamId)
        buf.putInt(targetCamId)
        buf.putInt(seq)
        buf.putShort(opus.size.toShort())
        buf.put(opus)
        return buf.array()
    }
}

class StudioCamTransport(
    private val deviceId: String,
    private val deviceName: String = Build.MODEL
) {
    var onTallyChanged: ((state: String, programScene: String, previewScene: String, onAir: Boolean) -> Unit)? = null
    var onDirectorCue: ((from: String, cue: String, pttActive: Boolean) -> Unit)? = null
    var onRemoteCamSet: ((JSONObject) -> Unit)? = null
    var onRosterSync: ((JSONObject) -> Unit)? = null
    var onIntercomPacket: ((ByteArray) -> Unit)? = null
    var onMediaClientConnected: (() -> Unit)? = null
    var onConnectionStateChanged: ((hubConnected: Boolean, mediaConnected: Boolean) -> Unit)? = null
    var onConnectionLost: (() -> Unit)? = null
    var onAuthError: ((reason: String) -> Unit)? = null
    var onHubDiscovered: ((hostIp: String, hostName: String) -> Unit)? = null

    @Volatile var isHubConnected = false
        private set
    @Volatile var isMediaConnected = false
        private set
    @Volatile var everConnectedHub = false
        private set
    @Volatile var lastHubRxMs: Long = 0L
        private set

    @Volatile var hubHost: String = ""
    @Volatile var pairingPin: String = ""
    private val running = AtomicBoolean(false)
    private val bgExec = Executors.newCachedThreadPool()

    // Bounded queue prevents latency accumulation over Wi-Fi; drops stale non-keyframes cleanly
    private data class QueuedPkt(val bytes: ByteArray, val isPriority: Boolean)
    private val mediaQueue = ArrayBlockingQueue<QueuedPkt>(24)

    private val sockLock = Any()
    private var mediaServer: ServerSocket? = null
    @Volatile private var mediaSock: Socket? = null
    @Volatile private var mediaOut: OutputStream? = null
    @Volatile private var controlSock: Socket? = null
    @Volatile private var controlOut: OutputStream? = null
    @Volatile private var udpSocket: DatagramSocket? = null
    @Volatile private var discoverySocket: DatagramSocket? = null
    // Random start, otherwise OBS drops our first packets after an app restart as duplicates
    private val seq = AtomicInteger(kotlin.random.Random.nextInt())
    @Volatile private var myCamId = 1 // OBS assigns the real one in hello_ack

    fun start(initialHubHost: String, initialPin: String = "") {
        hubHost = initialHubHost.trim()
        pairingPin = initialPin.trim()
        if (!running.compareAndSet(false, true)) return
        bgExec.execute { runMediaServer() }
        bgExec.execute { runMediaWriterLoop() }
        bgExec.execute { runControlClient() }
        bgExec.execute { runHeartbeatSenderLoop() }
        bgExec.execute { runUdpListener() }
        bgExec.execute { runDiscoveryListener() }
    }

    fun discoverHub() {
        bgExec.execute {
            try {
                val ds = discoverySocket ?: return@execute
                val probe = "STUDIOCAM_DISCOVER".toByteArray(Charsets.UTF_8)
                ds.send(DatagramPacket(probe, probe.size, InetAddress.getByName("255.255.255.255"), 47473))
            } catch (_: Exception) {}
        }
    }

    fun reconnectHub(newHost: String, newPin: String? = null) {
        hubHost = newHost.trim()
        if (newPin != null) pairingPin = newPin.trim()
        try { controlSock?.close() } catch (_: Exception) {}
    }

    fun stop() {
        running.set(false)
        try { mediaServer?.close() } catch (_: Exception) {}
        try { mediaSock?.close() } catch (_: Exception) {}
        try { controlSock?.close() } catch (_: Exception) {}
        try { udpSocket?.close() } catch (_: Exception) {}
        try { discoverySocket?.close() } catch (_: Exception) {}
    }

    private fun runDiscoveryListener() {
        try {
            val ds = DatagramSocket(null).apply {
                reuseAddress = true
                broadcast = true
                bind(InetSocketAddress(47473))
            }
            discoverySocket = ds
            discoverHub()
            val buf = ByteArray(1024)
            val pkt = DatagramPacket(buf, buf.size)
            while (running.get()) {
                ds.receive(pkt)
                val ip = pkt.address?.hostAddress ?: continue
                val msg = String(pkt.data, 0, pkt.length, Charsets.UTF_8).trim()
                if (!msg.startsWith("{")) continue
                val obj = try { JSONObject(msg) } catch (_: Exception) { continue }
                if (obj.optString("type") == "hub_beacon") {
                    val hostName = obj.optString("hostName", ip)
                    onHubDiscovered?.invoke(ip, hostName)
                    if (!isHubConnected && (hubHost.isBlank() || ip != hubHost) && !ip.startsWith("127.")) {
                        Log.i("StudioCamNet", "Auto-discovered OBS Hub at $ip ($hostName)")
                        reconnectHub(ip)
                    }
                }
            }
        } catch (e: Exception) {
            if (running.get()) Log.w("StudioCamNet", "Discovery listener ended: ${e.message}")
        }
    }

    private fun runMediaServer() {
        try {
            val srv = ServerSocket().apply {
                reuseAddress = true
                bind(InetSocketAddress(47470))
            }
            mediaServer = srv
            while (running.get()) {
                val sock = srv.accept()
                Log.i("StudioCamNet", "Media client connected from ${sock.inetAddress.hostAddress}")
                sock.tcpNoDelay = true
                sock.keepAlive = true
                sock.sendBufferSize = 512 * 1024
                // Say who we are first, so OBS can link this stream (USB included) to our tally
                try {
                    sock.getOutputStream().write(
                        ProtoFraming.packMediaFrame(
                            ProtoFraming.PKT_DEVICE_ID, 0, System.nanoTime() / 1000L, deviceId.toByteArray(Charsets.UTF_8)
                        )
                    )
                } catch (_: Exception) {
                    try { sock.close() } catch (_: Exception) {}
                    continue
                }
                synchronized(sockLock) {
                    val prev = mediaSock
                    mediaSock = sock
                    mediaOut = sock.getOutputStream()
                    mediaQueue.clear()
                    try { prev?.close() } catch (_: Exception) {}
                }
                isMediaConnected = true
                onConnectionStateChanged?.invoke(isHubConnected, true)
                onMediaClientConnected?.invoke()
                bgExec.execute { readMediaIncoming(sock) }
            }
        } catch (e: Exception) {
            Log.e("StudioCamNet", "MediaServer stopped", e)
        }
    }

    private fun readMediaIncoming(sock: Socket) {
        try {
            val input = java.io.DataInputStream(sock.getInputStream())
            val hdr = ByteArray(16)
            while (running.get() && !sock.isClosed) {
                input.readFully(hdr)
                if (hdr[0] != 'S'.code.toByte() || hdr[1] != 'C'.code.toByte()) break
                val ptype = hdr[2]
                val plen = ByteBuffer.wrap(hdr, 12, 4).order(ByteOrder.BIG_ENDIAN).int
                if (plen < 0 || plen > 1_048_576) break
                val body = ByteArray(plen)
                if (plen > 0) input.readFully(body)
                if (ptype == ProtoFraming.PKT_INTERCOM_OPUS && body.isNotEmpty()) {
                    onIntercomPacket?.invoke(body)
                }
            }
        } catch (_: Exception) {}
    }

    private fun runMediaWriterLoop() {
        while (running.get()) {
            var activeSock: Socket? = null
            try {
                val pkt = mediaQueue.poll(1500, java.util.concurrent.TimeUnit.MILLISECONDS)
                var activeOut: OutputStream?
                synchronized(sockLock) {
                    activeSock = mediaSock
                    activeOut = mediaOut
                }
                val out = activeOut ?: continue
                if (pkt != null) {
                    out.write(pkt.bytes)
                } else {
                    val ka = ProtoFraming.packMediaFrame(
                        ProtoFraming.PKT_KEEPALIVE, 0, System.nanoTime() / 1000L, ByteArray(0)
                    )
                    out.write(ka)
                }
            } catch (e: Exception) {
                Log.w("StudioCamNet", "Media write error: ${e.message}")
                synchronized(sockLock) {
                    if (mediaSock === activeSock) {
                        mediaOut = null
                        try { mediaSock?.close() } catch (_: Exception) {}
                        mediaSock = null
                        isMediaConnected = false
                        onConnectionStateChanged?.invoke(isHubConnected, false)
                    }
                }
            }
        }
    }

    private fun runUdpListener() {
        try {
            val ds = DatagramSocket(47472)
            udpSocket = ds
            val buf = ByteArray(2048)
            while (running.get()) {
                val pkt = DatagramPacket(buf, buf.size)
                ds.receive(pkt)
                if (pkt.length > 18) {
                    onIntercomPacket?.invoke(pkt.data.copyOfRange(0, pkt.length))
                }
            }
        } catch (_: Exception) {}
    }

    private fun runHeartbeatSenderLoop() {
        while (running.get()) {
            try {
                Thread.sleep(2500)
            } catch (_: Exception) {
                break
            }
            if (!running.get()) break
            if (isHubConnected) {
                sendControlJson(JSONObject().apply {
                    put("type", "ping")
                    put("ts", System.currentTimeMillis())
                })
                if (lastHubRxMs > 0 && System.currentTimeMillis() - lastHubRxMs > 6500L) {
                    Log.w("StudioCamNet", "OBS Hub heartbeat timeout; forcing reconnect")
                    try { controlSock?.close() } catch (_: Exception) {}
                }
            } else if (hubHost.isBlank()) {
                discoverHub()
            }
        }
    }

    private fun runControlClient() {
        while (running.get()) {
            val targetHost = if (hubHost.isNotBlank()) hubHost else "127.0.0.1"
            try {
                val sock = Socket()
                sock.connect(InetSocketAddress(targetHost, 47471), 2500)
                sock.soTimeout = 6500
                sock.tcpNoDelay = true
                sock.keepAlive = true
                if (hubHost.isBlank()) hubHost = targetHost
                controlSock = sock
                controlOut = sock.getOutputStream()
                isHubConnected = true
                everConnectedHub = true
                lastHubRxMs = System.currentTimeMillis()
                onConnectionStateChanged?.invoke(true, isMediaConnected)
                sendHello()

                val reader = BufferedReader(InputStreamReader(sock.getInputStream()))
                while (running.get()) {
                    val line = reader.readLine() ?: break
                    if (line.isBlank()) continue
                    lastHubRxMs = System.currentTimeMillis()
                    handleControlJson(JSONObject(line))
                }
            } catch (_: Exception) {
                // Handled in finally-style cleanup below
            }
            controlOut = null
            val wasConnected = isHubConnected
            isHubConnected = false
            onConnectionStateChanged?.invoke(false, isMediaConnected)
            if (wasConnected || everConnectedHub) {
                onConnectionLost?.invoke()
            }
            Thread.sleep(1500)
        }
    }

    private fun handleControlJson(obj: JSONObject) {
        when (obj.optString("type")) {
            "ping" -> {
                sendControlJson(JSONObject().apply {
                    put("type", "pong")
                    put("ts", obj.optLong("ts", System.currentTimeMillis()))
                })
            }
            "pong" -> Unit
            "hello_ack" -> myCamId = obj.optInt("camId", 1)
            "auth_error" -> {
                onAuthError?.invoke(obj.optString("reason", "Invalid StudioCam PIN"))
            }
            "tally_state" -> {
                val state = obj.optString("state", "standby")
                val pgm = obj.optString("programScene", "")
                val pvw = obj.optString("previewScene", "")
                val onAirObj = obj.optJSONObject("onAir")
                val onAir = (onAirObj?.optBoolean("streaming") == true) ||
                    (onAirObj?.optBoolean("recording") == true)
                onTallyChanged?.invoke(state, pgm, pvw, onAir)
            }
            "director_cue" -> {
                onDirectorCue?.invoke(
                    obj.optString("from", "Director"),
                    obj.optString("cue", ""),
                    obj.optBoolean("pttActive", false)
                )
            }
            "cam_set" -> onRemoteCamSet?.invoke(obj)
            "roster_sync" -> onRosterSync?.invoke(obj)
        }
    }

    fun sendControlJson(obj: JSONObject) {
        bgExec.execute {
            try {
                val bytes = (obj.toString() + "\n").toByteArray(Charsets.UTF_8)
                controlOut?.write(bytes)
                controlOut?.flush()
            } catch (_: Exception) {}
        }
    }

    private fun sendHello() {
        val hello = JSONObject().apply {
            put("type", "hello")
            put("role", "camera")
            put("pin", pairingPin)
            put("deviceId", deviceId)
            put("name", deviceName)
            put("os", "android")
            put("transport", "wifi_or_usb")
            put("lenses", JSONArray(listOf("ultra_wide", "wide", "telephoto")))
            put("codecs", JSONArray(listOf("h264", "hevc")))
            put("batteryPct", 95)
            put("thermal", "nominal")
            put("headsetConnected", false)
            put("intercomMode", "ifb_one_way")
        }
        sendControlJson(hello)
    }

    fun sendTelemetry(batteryPct: Int, headsetConnected: Boolean, mode: String, videoPaused: Boolean = false) {
        sendControlJson(JSONObject().apply {
            put("type", "telemetry")
            put("batteryPct", batteryPct)
            put("headsetConnected", headsetConnected)
            put("intercomMode", mode)
            put("videoPaused", videoPaused)
        })
    }

    fun sendCustomSceneSwitch(sceneName: String) {
        sendControlJson(JSONObject().apply {
            put("type", "obs_cmd")
            put("action", "switch_custom_scene")
            put("scene", sceneName)
        })
    }

    fun sendCueAck(cue: String) {
        sendControlJson(JSONObject().apply {
            put("type", "cue_ack")
            put("deviceId", deviceId)
            put("cue", cue)
            put("status", "copy")
        })
    }

    fun sendDirectorCue(targetDeviceId: String, cue: String) {
        sendControlJson(JSONObject().apply {
            put("type", "director_cue")
            put("targetDeviceId", targetDeviceId)
            put("from", "Mobile Director")
            put("cue", cue)
            put("pttActive", false)
        })
    }

    fun sendObsCommand(action: String, scene: String? = null, pin: String = pairingPin) {
        sendControlJson(JSONObject().apply {
            put("type", "obs_cmd")
            put("action", action)
            if (scene != null) put("scene", scene)
            put("pin", pin)
        })
    }

    fun sendVideoNAL(nal: ByteArray, isKeyframe: Boolean, isHevc: Boolean, ptsUs: Long) {
        if (mediaOut == null) return
        var flags = if (isHevc) ProtoFraming.FLAG_HEVC else ProtoFraming.FLAG_H264
        if (isKeyframe) flags = (flags.toInt() or ProtoFraming.FLAG_KEYFRAME.toInt()).toByte()
        val pkt = ProtoFraming.packMediaFrame(ProtoFraming.PKT_VIDEO_NAL, flags, ptsUs, nal)
        val item = QueuedPkt(pkt, isKeyframe)
        if (!mediaQueue.offer(item)) {
            if (isKeyframe) {
                mediaQueue.clear()
                mediaQueue.offer(item)
            }
        }
    }

    fun sendFaceMeta(x: Float, y: Float, w: Float, h: Float, conf: Float, ptsUs: Long) {
        if (mediaOut == null) return
        val payload = ProtoFraming.packFaceMeta(x, y, w, h, conf)
        val pkt = ProtoFraming.packMediaFrame(ProtoFraming.PKT_META_FACE, 0, ptsUs, payload)
        mediaQueue.offer(QueuedPkt(pkt, false))
    }

    fun sendCamAudioPcm(pcm: ByteArray, ptsUs: Long) {
        if (mediaOut == null) return
        val pkt = ProtoFraming.packMediaFrame(ProtoFraming.PKT_AUDIO_CAM, 0x01, ptsUs, pcm)
        mediaQueue.offer(QueuedPkt(pkt, true))
    }

    fun sendIntercomOpus(opus: ByteArray, targetCamId: Int, isDirector: Boolean) {
        bgExec.execute {
            try {
                val ds = udpSocket ?: return@execute
                val pkt = ProtoFraming.packIntercomUdp(true, isDirector, myCamId, targetCamId, seq.incrementAndGet(), opus)
                val addr = InetAddress.getByName(hubHost)
                ds.send(DatagramPacket(pkt, pkt.size, addr, 47472))
            } catch (_: Exception) {}
        }
    }

    fun sendIntercomPcm(pcm: ByteArray, targetCamId: Int, isDirector: Boolean) {
        bgExec.execute {
            try {
                val ds = udpSocket ?: return@execute
                val addr = InetAddress.getByName(hubHost)
                val half = pcm.size / 2
                for (part in 0..1) {
                    val start = part * half
                    val end = if (part == 0) half else pcm.size
                    val chunk = pcm.copyOfRange(start, end)
                    val pkt = ProtoFraming.packIntercomUdp(true, isDirector, myCamId, targetCamId, seq.incrementAndGet(), chunk)
                    pkt[3] = (pkt[3].toInt() or 0x08).toByte()
                    ds.send(DatagramPacket(pkt, pkt.size, addr, 47472))
                }
            } catch (_: Exception) {}
        }
    }
}
