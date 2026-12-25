"""Compares the video encoders that work on this computer: closeness to the drawn frames, size and time.

Usage: python tools/measure_encoders.py <project> [--animator engine/bin/animator] [--frames 24]

Each encoder makes the project's finished video, in a copy, with the engine's own settings. Then some of its frames
are compared with the same frames drawn as PNG. The settings of a hardware encoder in engine/src/export/ffmpeg.cpp
are good enough if its PSNR and SSIM are at least those of libx264 (SPEC.md section 12).
"""
import argparse, json, re, shutil, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ENCODERS = ["libx264", "h264_nvenc", "h264_amf", "h264_qsv"]


def main():
    options = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    options.add_argument("project", type=Path)
    options.add_argument("--animator", default=str(ROOT / "engine/bin/animator"))
    options.add_argument("--frames", type=int, default=24)
    options = options.parse_args()
    own = ROOT / "tools/ffmpeg/bin/ffmpeg.exe"
    ffmpeg = str(own) if own.exists() else shutil.which("ffmpeg") or sys.exit("FFmpeg is missing. Run tools/get_ffmpeg.py.")

    def animator(*args):
        done = subprocess.run([options.animator, *map(str, args)], capture_output=True)
        return json.loads(done.stdout)

    with tempfile.TemporaryDirectory() as temporary:
        folder = Path(temporary) / "project"
        shutil.copytree(options.project, folder, ignore=shutil.ignore_patterns(".animator", "previews", "final"))
        info = animator("project", "validate", folder)["data"]
        chosen = [(2 * i + 1) * info["frames"] // (2 * options.frames) for i in range(options.frames)]
        rate = info["frames"] * 1000 / info["duration_ms"]
        for i, frame in enumerate(chosen):
            shown = animator("scene", "preview", folder, "--at", int(frame * 1000 / rate) + 1, "--out", f"previews/drawn_{i:03}.png")
            assert shown["data"]["frame"] == frame, shown["data"]
        print(f"{'encoder':12} {'PSNR':>8} {'SSIM':>8} {'MB':>7} {'seconds':>8}")
        for encoder in ENCODERS:
            made = animator("render", "final", folder, "--encoder", encoder)
            if not made["ok"]:
                print(f"{encoder:12} does not work here")
                continue
            pick = "+".join(f"eq(n,{frame})" for frame in chosen)
            same = "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p,settb=1/25,setpts=N"
            graph = f"[0:v]select='{pick}',settb=1/25,setpts=N,split[a][b];[1:v]{same},split[c][d];[a][c]psnr;[b][d]ssim"
            result = subprocess.run([ffmpeg, "-hide_banner", "-i", str(folder / "final/video.mp4"), "-i", str(folder / "previews/drawn_%03d.png"), "-lavfi", graph, "-f", "null", "-"], capture_output=True, text=True)
            psnr, ssim = re.search(r"PSNR .*average:(\S+)", result.stderr), re.search(r"SSIM .*All:(\S+)", result.stderr)
            if not psnr or not ssim:
                sys.exit(result.stderr)
            print(f"{encoder:12} {float(psnr[1]):8.2f} {float(ssim[1]):8.5f} {made['outputs'][0]['bytes'] / 1e6:7.2f} {made['data']['seconds']['drawing_and_encoding']:8.1f}")


if __name__ == "__main__":
    main()
