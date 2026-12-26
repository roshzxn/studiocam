package com.studiocam.android.intercom

import android.annotation.SuppressLint
import android.content.Context
import android.media.*
import android.media.audiofx.AcousticEchoCanceler
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator
import android.util.Log
import java.util.concurrent.atomic.AtomicBoolean

class IntercomDedup(private val maxEntries: Int = 128) {
    private val lock = Any()
    private val order = ArrayDeque<Long>()
    private val seen = HashSet<Long>()

    /** Returns true if this (srcCamId, seq) packet has NOT been seen recently (#10). */
    fun accept(packet: ByteArray): Boolean {
        if (packet.size <= 18) return false
        val srcId = ((packet[4].toInt() and 0xFF) shl 24) or
            ((packet[5].toInt() and 0xFF) shl 16) or
            ((packet[6].toInt() and 0xFF) shl 8) or
            (packet[7].toInt() and 0xFF)
        val seq = ((packet[12].toInt() and 0xFF) shl 24) or
            ((packet[13].toInt() and 0xFF) shl 16) or
            ((packet[14].toInt() and 0xFF) shl 8) or
            (packet[15].toInt() and 0xFF)
        val key = (srcId.toLong() shl 32) or (seq.toLong() and 0xFFFFFFFFL)
        synchronized(lock) {
            if (!seen.add(key)) return false
            order.addLast(key)
            if (order.size > maxEntries) {
                seen.remove(order.removeFirst())
            }
            return true
        }
    }
}

class IntercomManager(private val context: Context) {
    private val audioMgr = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val running = AtomicBoolean(false)
    private val pttActive = AtomicBoolean(false)
    private val dedup = IntercomDedup()

    @Volatile var headsetConnected: Boolean = false
        private set
    @Volatile var allowSpeakerOverride: Boolean = false

    var onHeadsetChanged: ((Boolean) -> Unit)? = null
    var onTransmitPacket: ((ByteArray) -> Unit)? = null

    private var audioTrack: AudioTrack? = null

    fun start() {
        if (!running.compareAndSet(false, true)) return
        refreshHeadsetStatus()
        audioMgr.registerAudioDeviceCallback(object : AudioDeviceCallback() {
            override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>?) = refreshHeadsetStatus()
            override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>?) = refreshHeadsetStatus()
        }, null)

        val bufSize = AudioTrack.getMinBufferSize(
            48000, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT
        )
        audioTrack = AudioTrack.Builder()
            .setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                    .build()
            )
            .setAudioFormat(
                AudioFormat.Builder()
                    .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .setSampleRate(48000)
                    .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                    .build()
            )
            .setBufferSizeInBytes(bufSize.coerceAtLeast(3840))
            .build().apply {
                setVolume(1.0f)
                play()
            }
    }

    fun stop() {
        running.set(false)
        pttActive.set(false)
        try { audioTrack?.stop(); audioTrack?.release() } catch (_: Exception) {}
    }

    fun refreshHeadsetStatus() {
        val outputs = audioMgr.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
        val hasEar = outputs.any { d ->
            when (d.type) {
                AudioDeviceInfo.TYPE_WIRED_HEADSET,
                AudioDeviceInfo.TYPE_WIRED_HEADPHONES,
                AudioDeviceInfo.TYPE_BLUETOOTH_A2DP,
                AudioDeviceInfo.TYPE_BLUETOOTH_SCO,
                AudioDeviceInfo.TYPE_USB_HEADSET -> true
                else -> Build.VERSION.SDK_INT >= 31 && d.type == AudioDeviceInfo.TYPE_BLE_HEADSET
            }
        }
        headsetConnected = hasEar
        onHeadsetChanged?.invoke(hasEar)
    }

    fun receiveIntercomPacket(packet: ByteArray) {
        if (!headsetConnected && !allowSpeakerOverride) return
        if (!dedup.accept(packet)) return
        val flags = packet[3].toInt()
        if ((flags and 0x08) != 0) {
            val pcmLen = ((packet[16].toInt() and 0xFF) shl 8) or (packet[17].toInt() and 0xFF)
            if (packet.size >= 18 + pcmLen && pcmLen > 0) {
                audioTrack?.write(packet, 18, pcmLen)
            }
        } else {
            Log.d("StudioCamIntercom", "Ignored non-PCM16 intercom pkt flags=$flags len=${packet.size}")
        }
    }

    @SuppressLint("MissingPermission")
    fun setPttActive(active: Boolean) {
        pttActive.set(active)
        if (active) {
            Thread {
                val minBuf = AudioRecord.getMinBufferSize(
                    48000, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT
                )
                val rec = AudioRecord(
                    MediaRecorder.AudioSource.VOICE_COMMUNICATION,
                    48000,
                    AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_16BIT,
                    minBuf.coerceAtLeast(3840)
                )
                val aec = if (AcousticEchoCanceler.isAvailable()) {
                    AcousticEchoCanceler.create(rec.audioSessionId)?.apply { enabled = true }
                } else null

                val pcm = ByteArray(1920) // 20 ms @ 48 kHz mono
                rec.startRecording()
                while (pttActive.get() && running.get()) {
                    val n = rec.read(pcm, 0, pcm.size)
                    if (n > 0) {
                        onTransmitPacket?.invoke(pcm.copyOf(n))
                    }
                }
                rec.stop()
                rec.release()
                aec?.release()
            }.start()
        }
    }

    fun triggerTallyHaptic(isLive: Boolean) {
        val vib = context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator ?: return
        val ms = if (isLive) 90L else 40L
        vib.vibrate(VibrationEffect.createOneShot(ms, VibrationEffect.DEFAULT_AMPLITUDE))
    }
}
