"""GStreamer 解码：MPEG-TS 文件 → 视频帧（appsink），统计帧数 / 分辨率。"""

from __future__ import annotations

from dataclasses import dataclass


@dataclass
class DecodeStats:
    frames: int = 0
    width: int = 0
    height: int = 0
    pipeline: str = ""


def _gst():
    import gi

    gi.require_version("Gst", "1.0")
    from gi.repository import Gst

    if not Gst.is_initialized():
        Gst.init(None)
    return Gst


def decode_ts(path: str, max_frames: int = 0) -> DecodeStats:
    """把 MPEG-TS 文件解成帧，返回统计。需要 GStreamer + 插件在环境里。"""
    Gst = _gst()
    desc = (
        f'filesrc location="{path}" ! tsdemux ! decodebin ! videoconvert ! '
        "appsink name=sink sync=false max-buffers=4 drop=true"
    )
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
                    s = caps.get_structure(0)
                    try:
                        stats.width = int(s.get_value("width"))
                        stats.height = int(s.get_value("height"))
                    except TypeError:
                        pass
            if max_frames and stats.frames >= max_frames:
                break
    finally:
        pipeline.set_state(Gst.State.NULL)
    return stats
