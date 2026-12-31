"""GStreamer 解码：MPEG-TS 文件 → 视频帧（appsink），统计帧数 / 分辨率。"""

from __future__ import annotations

from dataclasses import dataclass


@dataclass
class DecodeStats:
    frames: int = 0
    width: int = 0
    height: int = 0
    codec: str = ""
    pipeline: str = ""


def _gst():
    import gi

    gi.require_version("Gst", "1.0")
    from gi.repository import Gst

    if not Gst.is_initialized():
        Gst.init(None)
    return Gst


def _run_pipeline(desc: str, max_frames: int) -> DecodeStats:
    Gst = _gst()
    pipeline = Gst.parse_launch(desc)
    sink = pipeline.get_by_name("sink")
    stats = DecodeStats(pipeline=desc)
    pipeline.set_state(Gst.State.PLAYING)
    try:
        while True:
            sample = sink.emit("pull-sample")
            if sample is None:
                break
            buf = sample.get_buffer()
            if buf is None:
                continue
            stats.frames += 1
            if stats.frames == 1:
                caps = sample.get_caps()
                if caps is not None and caps.get_size() > 0:
                    st = caps.get_structure(0)
                    try:
                        stats.width = int(st.get_value("width"))
                        stats.height = int(st.get_value("height"))
                    except TypeError:
                        pass
            if max_frames and stats.frames >= max_frames:
                break
    finally:
        pipeline.set_state(Gst.State.NULL)
    return stats


def decode_ts(path: str, max_frames: int = 0, decoder: str = "sw", codec: str = "auto") -> DecodeStats:
    """把 MPEG-TS 文件解成帧，返回统计。decoder="vaapi" 走 VAAPI 硬解；codec=auto/h264/h265。"""
    if decoder == "vaapi":
        codecs = [codec] if codec in ("h264", "h265") else ["h264", "h265"]
        last = DecodeStats(pipeline="")
        for c in codecs:
            parse = "h264parse" if c == "h264" else "h265parse"
            dec = "vah264dec" if c == "h264" else "vah265dec"
            desc = (
                f'filesrc location="{path}" ! tsdemux ! {parse} ! {dec} ! '
                "vapostproc ! videoconvert ! "
                "appsink name=sink sync=false max-buffers=4 drop=true"
            )
            st = _run_pipeline(desc, max_frames)
            st.codec = c
            last = st
            if st.frames > 0:
                return st
        return last
    desc = (
        f'filesrc location="{path}" ! tsdemux ! decodebin ! videoconvert ! '
        "appsink name=sink sync=false max-buffers=4 drop=true"
    )
    st = _run_pipeline(desc, max_frames)
    st.codec = "auto"
    return st
