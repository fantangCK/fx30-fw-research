"""Read-only checks on original OG MP4s and M01.XML. Requires FFmpeg."""
import argparse
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import subprocess
from xml.etree import ElementTree


def audit(path):
    video = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=codec_name,profile,pix_fmt,width,height,level,r_frame_rate,time_base,nb_frames:packet=pts,dts,duration,size,flags",
        "-of", "json", str(path)]))
    stream, = video["streams"]
    packets = video["packets"]
    count = int(stream["nb_frames"])
    step = 1 / (Fraction(stream["time_base"]) * Fraction(stream["r_frame_rate"]))
    if not packets or count != len(packets) or "K" not in packets[0]["flags"]:
        raise ValueError(f"{path}: sample count or initial keyframe")
    for key in ("dts", "pts"):
        times = [int(packet[key]) for packet in packets]
        if key == "pts":
            times.sort()  # presentation order, not decode order
        if any(b - a != step for a, b in zip(times, times[1:])):
            raise ValueError(f"{path}: discontinuous {key}")
    if any(int(p["duration"]) != step for p in packets):
        raise ValueError(f"{path}: sample duration")
    result = subprocess.run([
        "ffmpeg", "-nostdin", "-v", "error", "-xerror", "-err_detect", "explode",
        "-i", str(path), "-map", "0:v:0", "-fps_mode", "passthrough",
        "-progress", "pipe:1", "-f", "null", "-"], check=True, capture_output=True, text=True)
    progress = dict(line.split("=", 1) for line in result.stdout.splitlines() if "=" in line)
    if result.stderr or progress.get("progress") != "end" or int(progress["frame"]) != count:
        raise ValueError(f"{path}: incomplete decode {result.stderr}")
    sidecar = path.with_name(path.stem + "M01.XML")
    xml = {}
    if sidecar.is_file():
        root = ElementTree.parse(sidecar)
        xml = {node.tag.split("}")[-1]: node.attrib for node in root.iter()
               if node.tag.split("}")[-1] in ("VideoLayout", "VideoFrame", "Duration")}
    with path.open("rb") as f:
        digest = hashlib.file_digest(f, "sha256").hexdigest()
    return dict(file=path.name, sha256=digest, stream=stream, decoded=count,
                initial_packets=packets[:6], xml=xml)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    clips = sorted(p for p in args.folder.iterdir() if p.suffix.lower() == ".mp4")
    if not clips:
        parser.error("No MP4 files")
    print(json.dumps([audit(p) for p in clips], indent=2))
