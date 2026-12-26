#!/usr/bin/env python3
"""
StudioCam v2 Mock Camera Simulator.

Streams synthetic H.264/MJPEG video frames, face-tracking metadata, and telemetry
to the OBS plugin (or tests control/tally/intercom round-trips) without requiring
a physical phone.
"""
import argparse
import json
import socket
import struct
import subprocess
import threading
import time

PROTO_MAGIC = b"SC"
PKT_VIDEO_NAL = 1
PKT_INTERCOM_OPUS = 3
PKT_META_FACE = 4
PKT_DEVICE_ID = 7
FLAG_CODEC_H264 = 0x01
FLAG_KEYFRAME = 0x10


def pack_media(pkt_type: int, flags: int, ts_us: int, payload: bytes) -> bytes:
    header = struct.pack(">2sBBQ I", PROTO_MAGIC, pkt_type, flags, ts_us, len(payload))
    return header + payload


def start_control_client(host: str, port: int, name: str, device_id: str, headset: bool, pin: str):
    while True:
        try:
            s = socket.create_connection((host, port), timeout=5.0)
            s.settimeout(None)
            hello = {
                "type": "hello",
                "role": "camera",
                "pin": pin,
                "deviceId": device_id,
                "name": name,
                "os": "ios",
                "transport": "wifi",
                "lenses": ["ultra_wide", "wide", "telephoto"],
                "codecs": ["h264", "hevc"],
                "batteryPct": 94,
                "thermal": "nominal",
                "headsetConnected": headset,
                "intercomMode": "ifb_one_way",
            }
            s.sendall((json.dumps(hello) + "\n").encode("utf-8"))
            print(f"[control:{name}] connected to {host}:{port}")
            buf = b""
            while True:
                chunk = s.recv(4096)
                if not chunk:
                    break
                buf += chunk
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    if not line.strip():
                        continue
                    msg = json.loads(line.decode("utf-8"))
                    mtype = msg.get("type")
                    if mtype == "ping":
                        s.sendall((json.dumps({"type": "pong", "ts": msg.get("ts", 0)}) + "\n").encode("utf-8"))
                    elif mtype == "auth_error":
                        print(f"[AUTH_ERROR:{name}] {msg.get('reason')} (pass --pin <OBS_DOCK_PIN>)")
                    elif mtype == "tally_state":
                        print(
                            f"[TALLY:{name}] state={msg.get('state').upper()} "
                            f"program={msg.get('programScene')} preview={msg.get('previewScene')}"
                        )
                    elif mtype == "director_cue":
                        print(f"[CUE:{name}] from={msg.get('from')} cue={msg.get('cue')} ptt={msg.get('pttActive')}")
                        ack = {
                            "type": "cue_ack",
                            "deviceId": device_id,
                            "cue": msg.get("cue", ""),
                            "status": "copy",
                        }
                        s.sendall((json.dumps(ack) + "\n").encode("utf-8"))
                    elif mtype == "cam_set":
                        print(f"[CAM_SET:{name}] {msg}")
        except Exception as exc:
            print(f"[control:{name}] reconnecting ({exc})")
            time.sleep(2.0)


def stream_h264_server(listen_port: int, fps: int, width: int, height: int, device_id: str):
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", listen_port))
    srv.listen(4)
    print(f"[media] mock H.264 Annex-B camera listening on 0.0.0.0:{listen_port}")

    while True:
        conn, addr = srv.accept()
        print(f"[media] OBS source connected from {addr}")
        conn.sendall(pack_media(PKT_DEVICE_ID, 0, 0, device_id.encode("utf-8")))
        cmd = [
            "ffmpeg",
            "-hide_banner",
            "-loglevel",
            "error",
            "-f",
            "lavfi",
            "-i",
            f"testsrc=size={width}x{height}:rate={fps}",
            "-pix_fmt",
            "yuv420p",
            "-c:v",
            "libx264",
            "-preset",
            "ultrafast",
            "-tune",
            "zerolatency",
            "-g",
            str(fps),
            "-f",
            "h264",
            "-",
        ]
        proc = subprocess.Popen(cmd, stdout=subprocess.PIPE)
        try:
            start = time.monotonic()
            frame_idx = 0
            # Read Annex-B access units / chunks cleanly
            while True:
                data = proc.stdout.read(65536)
                if not data:
                    break
                ts_us = int((time.monotonic() - start) * 1_000_000)
                pkt = pack_media(PKT_VIDEO_NAL, FLAG_CODEC_H264 | FLAG_KEYFRAME, ts_us, data)
                conn.sendall(pkt)
                if frame_idx % 5 == 0:
                    face = struct.pack(">5f", 0.35, 0.20, 0.30, 0.45, 0.96)
                    conn.sendall(pack_media(PKT_META_FACE, 0, ts_us, face))
                frame_idx += 1
        except Exception as exc:
            print(f"[media] client disconnected: {exc}")
        finally:
            proc.kill()
            conn.close()


def main():
    p = argparse.ArgumentParser(description="StudioCam v2 mock camera")
    p.add_argument("--name", default="iPhone Cam 1")
    p.add_argument("--id", default="mock-iphone-01")
    p.add_argument("--hub-host", default="127.0.0.1")
    p.add_argument("--pin", default="", help="6-digit Pairing PIN shown in OBS StudioCam Dock")
    p.add_argument("--control-port", type=int, default=47471)
    p.add_argument("--media-port", type=int, default=47470)
    p.add_argument("--fps", type=int, default=30)
    p.add_argument("--width", type=int, default=1280)
    p.add_argument("--height", type=int, default=720)
    p.add_argument("--no-headset", action="store_true")
    args = p.parse_args()

    t = threading.Thread(
        target=start_control_client,
        args=(args.hub_host, args.control_port, args.name, args.id, not args.no_headset, args.pin),
        daemon=True,
    )
    t.start()
    stream_h264_server(args.media_port, args.fps, args.width, args.height, args.id)


if __name__ == "__main__":
    main()
