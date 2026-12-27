#!/usr/bin/env python3
"""try_obs.py <folder with gpu265-obs.so, libgpu265.so, data/> <a video>: records with the add-on in a real OBS (Linux, Xvfb), and looks
at the files. Needs obs-studio, xvfb, ffmpeg and `pip install obsws-python`. About a minute and a half; writes into ./obs_try."""
import json, os, re, shutil, signal, subprocess, sys, time
from pathlib import Path
import logging

import obsws_python

logging.disable(logging.CRITICAL)

SRC, VIDEO = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
ROOT = Path("obs_try").resolve()
bad = 0


def ok(name, good, more=""):
    global bad
    bad += not good
    print(("ok   " if good else "BAD  ") + name + (f": {more}" if more != "" else ""), flush=True)


def home(case, port, ini="", rec=None, library=True, fps=60, size=(1920, 1080), fmt="mkv"):
    h = ROOT / case
    shutil.rmtree(h, ignore_errors=True)
    c = h / "obs-studio"
    prof, scenes, plug = c / "basic/profiles/T", c / "basic/scenes", c / "plugins/gpu265-obs"
    for d in (prof, scenes, plug / "bin/64bit", h / "rec"):
        d.mkdir(parents=True)
    shutil.copytree(SRC / "data", plug / "data")
    shutil.copy(SRC / "gpu265-obs.so", plug / "bin/64bit")
    if library:
        os.link(SRC / "libgpu265.so", plug / "bin/64bit/libgpu265.so")
    g = "[General]\nFirstRun=true\nInfoIncrement=999\nLastVersion=503316480\nEnableAutoUpdates=false\n[Basic]\nProfile=T\nProfileDir=T\nSceneCollection=T\nSceneCollectionFile=T\n[BasicWindow]\nSysTrayEnabled=false\n"
    (c / "global.ini").write_text(g)
    (c / "user.ini").write_text(g)
    (prof / "basic.ini").write_text(f"[General]\nName=T\n[Output]\nMode=Advanced\n[AdvOut]\nRecType=Standard\nRecEncoder=gpu265_hevc\nRecFilePath={h / 'rec'}\nRecFormat2={fmt}\nRecTracks=1\nEncoder=obs_x264\n"
                                    f"[Video]\nBaseCX={size[0]}\nBaseCY={size[1]}\nOutputCX={size[0]}\nOutputCY={size[1]}\nFPSType=1\nFPSInt={fps}\n{ini}")
    (c / "plugin_config/obs-websocket").mkdir(parents=True)
    (c / "plugin_config/obs-websocket/config.json").write_text(json.dumps({"alerts_enabled": False, "auth_required": True, "first_load": False, "server_enabled": True, "server_password": "test", "server_port": port}))
    (prof / "recordEncoder.json").write_text(json.dumps(rec or {"crf": 22, "preset": "faster"}))
    (scenes / "T.json").write_text(json.dumps({
        "name": "T", "current_scene": "S", "current_program_scene": "S", "scene_order": [{"name": "S"}],
        "sources": [{"id": "ffmpeg_source", "name": "V", "settings": {"local_file": str(VIDEO), "looping": True, "is_local_file": True}},
                    {"id": "scene", "name": "S", "settings": {"id_counter": 1, "items": [{"name": "V", "id": 1, "visible": True, "scale": {"x": 1.0, "y": 1.0}, "pos": {"x": 0.0, "y": 0.0}}]}}]}))
    return h


def run(case, port, seconds=8, again=False, record=True, **k):
    h = home(case, port, **k)
    log = open(h / "out.txt", "w")
    env = {**os.environ, "XDG_CONFIG_HOME": str(h), "QT_QPA_PLATFORM": "xcb", "LIBGL_ALWAYS_SOFTWARE": "1"}
    p = subprocess.Popen(["xvfb-run", "-a", "-s", "-screen 0 1280x800x24", "obs", "--multi", "--profile", "T", "--collection", "T", "--disable-updater", "--disable-missing-files-check",
                          "--websocket_port", str(port), "--websocket_password", "test"], env=env, stdout=log, stderr=log, start_new_session=True)
    info = {}
    try:
        ws = None
        for _ in range(60):
            try:
                ws = obsws_python.ReqClient(host="localhost", port=port, password="test", timeout=20)
                ws.get_version()
                break
            except Exception:
                ws = None
                time.sleep(0.5)
        if not ws:
            raise RuntimeError("OBS did not answer")
        time.sleep(1.5)
        for _ in range((2 if again else 1) if record else 0):
            ws.start_record()
            time.sleep(seconds)
            s = ws.get_stats()
            info = {"on": ws.get_record_status().output_active, "skipped": s.output_skipped_frames, "total": s.output_total_frames}
            if info["on"]:
                ws.stop_record()
            for _ in range(40):
                if not ws.get_record_status().output_active:
                    break
                time.sleep(0.25)
            time.sleep(1)
    except Exception as e:
        info["error"] = repr(e)
    finally:
        for pid in subprocess.run(["pgrep", "-s", str(p.pid), "-x", "obs"], capture_output=True, text=True).stdout.split():
            os.kill(int(pid), signal.SIGINT)
        try:
            p.wait(20)
            info["quit"] = True
        except subprocess.TimeoutExpired:
            os.killpg(p.pid, signal.SIGKILL)
            info["quit"] = False
    text = (h / "out.txt").read_text(errors="replace") + "".join(f.read_text(errors="replace") for f in (h / "obs-studio/logs").glob("*.txt"))
    info["log"] = sorted(set(re.findall(r"\[gpu265\].*", text)))
    info["crash"] = "core dumped" in text or "Segmentation" in text
    return info, sorted((h / "rec").glob("*")), text


def look(f):
    q = lambda *a: json.loads(subprocess.run(["ffprobe", "-v", "error", *a, "-of", "json", str(f)], capture_output=True, text=True).stdout)
    v = next(s for s in q("-show_streams")["streams"] if s["codec_type"] == "video")
    pk = q("-select_streams", "v", "-show_entries", "packet=pts_time,dts_time,flags")["packets"]
    t = sorted(float(x["pts_time"]) for x in pk)
    d = [float(x["dts_time"]) for x in pk if "dts_time" in x]
    e = subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-i", str(f), "-map", "0:v", "-f", "null", "-"], capture_output=True, text=True)
    return v, t, d, e.stderr.strip()


def check(case, info, files, n, fps, seconds, want=()):
    ok(f"{case}: recorded, OBS still well", info.get("on") and not info["crash"] and info["quit"] and "error" not in info, {k: v for k, v in info.items() if k != "log"})
    print("     " + "\n     ".join(info["log"]))
    ok(f"{case}: files", len(files) == n, [x.name for x in files])
    for f in files:
        v, t, d, err = look(f)
        gaps = [b - a for a, b in zip(t, t[1:]) if b < t[-1] - 0.1]  # where OBS stops it cuts in decoding order: the last few pictures have holes, with x264 too
        ok(f"{case}: H.265, {v['width']} x {v['height']}, {v.get('pix_fmt')}, {len(t)} pictures in {t[-1] - t[0]:.2f} s", v["codec_name"] == "hevc" and t[-1] - t[0] > seconds - 1.5)
        ok(f"{case}: begins at 0, steady pictures", t[0] < 0.1 and max(gaps) < 1.6 / fps, f"first {t[0]:.3f}, longest gap {max(gaps) * 1000:.1f} ms")
        ok(f"{case}: decoding order rises", all(a <= b for a, b in zip(d, d[1:])))
        ok(f"{case}: ffmpeg decodes it without a word", not err, err[-300:])
        for key, val in want:
            ok(f"{case}: {key} is {val}", v.get(key) == val, v.get(key))


todo = sys.argv[3:] or ["1080p60", "mp4small", "hdr", "fullrange", "nolib", "nocard"]
if "1080p60" in todo:
    i, f, _ = run("1080p60", 4461, again=True)
    check("1080p60", i, f, 2, 60, 8, [("color_space", "bt709"), ("color_range", "tv"), ("r_frame_rate", "60/1")])
if "mp4small" in todo:
    i, f, _ = run("mp4small", 4462, fmt="mp4", fps=30, size=(1280, 720), rec={"crf": 24, "preset": "small", "keyint_sec": 2}, ini="ColorFormat=I420\n")
    check("mp4small", i, f, 1, 30, 8, [("color_range", "tv")])
if "hdr" in todo:
    i, f, _ = run("hdr", 4463, fps=30, rec={"crf": 22, "preset": "fast"}, ini="ColorFormat=P010\nColorSpace=2100PQ\nHdrNominalPeakLevel=1000\n")
    check("hdr", i, f, 1, 30, 8, [("color_transfer", "smpte2084"), ("color_primaries", "bt2020")])
if "fullrange" in todo:
    i, f, _ = run("fullrange", 4466, seconds=2, ini="ColorRange=Full\n")
    ok("full colour range: refused, with the reason in the log", not f and not i["on"] and any("range is Full" in x for x in i["log"]), i)
if "nolib" in todo:
    i, f, _ = run("nolib", 4464, record=False, library=False)
    ok("without the library: OBS runs, the log says what to do", not i["crash"] and i["quit"] and any("is missing" in x for x in i["log"]), i)
if "nocard" in todo:
    os.environ["CUDA_VISIBLE_DEVICES"] = "-1"
    i, f, _ = run("nocard", 4465, record=False)
    ok("without a card: OBS runs, the log says so", not i["crash"] and i["quit"] and any("no NVIDIA card" in x for x in i["log"]), i)
print("ALL PASSED" if not bad else f"{bad} FAILED")
sys.exit(bad > 0)
