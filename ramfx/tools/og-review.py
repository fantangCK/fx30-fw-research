"""Read-only source audit and real-time review copies. No camera/card writes."""
from pathlib import Path
import subprocess as sp
import json
from fractions import Fraction
from collections import Counter

root = Path(__file__).resolve().parents[2]
folder = root / "dumps/og"


def probe(path):
    return json.loads(sp.check_output(["ffprobe","-v","error","-show_entries",
        "stream=width,height,codec_type,r_frame_rate,nb_frames,duration,channels",
        "-of","json",str(path)]))["streams"]


def review(path, output):
    streams = probe(path)
    vid, = [s for s in streams if s["codec_type"]=="video"]
    aud, = [s for s in streams if s["codec_type"]=="audio"]
    rate = Fraction(vid["r_frame_rate"])
    frames = json.loads(sp.check_output(["ffprobe","-v","error","-select_streams","v:0",
        "-show_entries","frame=pts_time,pict_type,key_frame,pkt_size","-of","json",str(path)]))["frames"]
    assert len(frames)==int(vid["nb_frames"])
    assert all(Fraction(f["pts_time"])==i/rate for i,f in enumerate(frames))
    print(path.stem,rate,Counter(f["pict_type"] for f in frames),
          "keyframes", [i for i,f in enumerate(frames) if f["key_frame"]])
    if rate!=50 and vid["width"]!=5760:
        return
    dest = output / (path.stem+"-review.mp4")
    sp.run(["ffmpeg","-nostdin","-n","-v","error","-xerror","-i",str(path),
        "-map","0:v:0","-map","0:a:0","-vf","scale=1620:1080:flags=lanczos,setsar=1",
        "-fps_mode","passthrough","-c:v","libx264","-preset","veryfast","-crf","17",
        "-pix_fmt","yuv420p","-bf","0","-g",str(int(rate)),"-c:a","aac","-b:a","320k",
        "-movflags","+faststart",str(dest)],check=True)
    v,a = probe(dest)
    assert (v["width"],v["height"])==(1620,1080)
    assert all(v[k]==vid[k] for k in ("r_frame_rate","nb_frames","duration"))
    assert a["channels"]==aud["channels"] and abs(float(a["duration"])-float(aud["duration"]))<0.025
    sp.run(["ffmpeg","-nostdin","-v","error","-xerror","-i",str(dest),"-f","null","-"],check=True)
    print("PASS",dest)


if __name__=="__main__":
    output = folder/"review"
    output.mkdir(exist_ok=True)
    for path in sorted(folder.glob("*.MP4")):
        review(path,output)
