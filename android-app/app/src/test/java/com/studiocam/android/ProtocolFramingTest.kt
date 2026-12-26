package com.studiocam.android

import com.studiocam.android.intercom.IntercomDedup
import com.studiocam.android.network.ProtoFraming
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

class ProtocolFramingTest {
    @Test
    fun mediaFrameHeaderMatchesWireSpec() {
        val payload = byteArrayOf(0x00, 0x00, 0x00, 0x01, 0x67)
        val pkt = ProtoFraming.packMediaFrame(
            ProtoFraming.PKT_VIDEO_NAL,
            (ProtoFraming.FLAG_H264.toInt() or ProtoFraming.FLAG_KEYFRAME.toInt()).toByte(),
            987654321L,
            payload
        )
        assertEquals(16 + payload.size, pkt.size)
        assertEquals('S'.code.toByte(), pkt[0])
        assertEquals('C'.code.toByte(), pkt[1])
        val buf = ByteBuffer.wrap(pkt).order(ByteOrder.BIG_ENDIAN)
        assertEquals(987654321L, buf.getLong(4))
        assertEquals(payload.size, buf.getInt(12))
    }

    @Test
    fun intercomUdpHeaderMatchesWireSpec() {
        val opus = byteArrayOf(1, 2, 3)
        val pkt = ProtoFraming.packIntercomUdp(true, true, 0, 2, 42, opus)
        assertEquals(18 + opus.size, pkt.size)
        assertEquals('S'.code.toByte(), pkt[0])
        assertEquals('I'.code.toByte(), pkt[1])
        val buf = ByteBuffer.wrap(pkt).order(ByteOrder.BIG_ENDIAN)
        assertEquals(2, buf.getInt(8))
        assertEquals(42, buf.getInt(12))
        assertEquals(opus.size.toShort(), buf.getShort(16))
    }

    @Test
    fun intercomDedupRejectsDuplicateUdpAndTcpPackets() {
        val dedup = IntercomDedup()
        val pcm = ByteArray(960)
        val p1 = ProtoFraming.packIntercomUdp(true, true, 0, 1, 100, pcm)
        val p1Dup = p1.copyOf()
        val p2 = ProtoFraming.packIntercomUdp(true, true, 0, 1, 101, pcm)
        val p3OtherSrc = ProtoFraming.packIntercomUdp(true, false, 2, 1, 100, pcm)

        assertTrue(dedup.accept(p1))
        assertFalse(dedup.accept(p1Dup))
        assertTrue(dedup.accept(p2))
        assertTrue(dedup.accept(p3OtherSrc))
    }
}
