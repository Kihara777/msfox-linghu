"""输出层：v4l2loopback 虚拟摄像头（GStreamer → /dev/videoN）。"""

from __future__ import annotations


def v4l2_play(
    ts_path: str,
    device: str = "/dev/video10",
    decoder: str = "sw",
    timeout: float = 15.0,
) -> dict:
    """把 MPEG-TS 解码后写入 v4l2loopback 设备（LAN webcam 的帧源）。"""
    from .media import _gst

    Gst = _gst()
    if decoder == "vaapi":
        desc = (
            f'filesrc location="{ts_path}" ! tsdemux ! h264parse ! vah264dec ! '
            f"vapostproc ! videoconvert ! video/x-raw,format=YUY2 ! v4l2sink device={device}"
        )
    else:
        desc = (
            f'filesrc location="{ts_path}" ! tsdemux ! h264parse ! avdec_h264 ! '
            f"videoconvert ! video/x-raw,format=YUY2 ! v4l2sink device={device}"
        )
    pipeline = Gst.parse_launch(desc)
    pipeline.set_state(Gst.State.PLAYING)
    bus = pipeline.get_bus()
    msg = bus.timed_pop_filtered(
        int(timeout * Gst.SECOND), Gst.MessageType.EOS | Gst.MessageType.ERROR
    )
    result = {
        "device": device,
        "decoder": decoder,
        "event": str(msg.type) if msg is not None else "timeout",
        "error": "",
    }
    if msg is not None and msg.type == Gst.MessageType.ERROR:
        err, dbg = msg.parse_error()
        result["error"] = f"{err.message} ({dbg})"
    pipeline.set_state(Gst.State.NULL)
    return result


def view_ts(ts_path: str, decoder: str = "sw", timeout: float = 30.0) -> dict:
    """用 GStreamer 窗口播放 TS（监看）。需要图形会话（Wayland/X11）。"""
    from .media import _gst

    Gst = _gst()
    if decoder == "vaapi":
        desc = (
            f'filesrc location="{ts_path}" ! tsdemux ! h264parse ! vah264dec ! '
            "vapostproc ! videoconvert ! autovideosink sync=false"
        )
    else:
        desc = (
            f'filesrc location="{ts_path}" ! tsdemux ! decodebin ! videoconvert ! '
            "autovideosink sync=false"
        )
    pipeline = Gst.parse_launch(desc)
    pipeline.set_state(Gst.State.PLAYING)
    bus = pipeline.get_bus()
    msg = bus.timed_pop_filtered(int(timeout * Gst.SECOND), Gst.MessageType.EOS | Gst.MessageType.ERROR)
    result = {"event": str(msg.type) if msg is not None else "timeout", "error": ""}
    if msg is not None and msg.type == Gst.MessageType.ERROR:
        err, dbg = msg.parse_error()
        result["error"] = f"{err.message} ({dbg})"
    pipeline.set_state(Gst.State.NULL)
    return result
