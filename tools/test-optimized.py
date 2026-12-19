"""Run against a private client. Leave all outputs in a temporary directory."""
import argparse
import json
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time

p = argparse.ArgumentParser()
p.add_argument("exe", type=Path)
p.add_argument("client", type=Path)
p.add_argument("--dragon", action="store_true")
args = p.parse_args()
root = args.client.resolve() / "res/BrickModels/newcontent"
exe = args.exe.resolve()


def call(*cmd, error=None):
    r = subprocess.run([exe, *cmd], cwd=d, capture_output=True, text=True, timeout=600)
    if error:
        assert r.returncode and error in r.stderr and not r.stdout, r
        return
    assert not r.returncode, r.stderr
    return json.loads(r.stdout)


with tempfile.TemporaryDirectory(prefix="cop2-tests-") as tmp:
    d = Path(tmp)
    out = d / "test.nif"
    report = d / "report.json"
    mask = d / "mask.json"
    cfg = d / "settings.toml"
    icon = d / "test.png"
    src = root / "garden_picnicbench.lxfml"
    build = ["build", src, "--client", args.client.resolve(), "--output", out,
             "--config", cfg, "--report", report, "--replace", "--optimize", "--mask", mask]
    for threads in (1, 2):
        cfg.write_text(f"threads={threads}\nmax_rays=10000000\n")
        info = call(*build, "--icon", icon)
        assert info["renderComponent"]["shader_id"] == 100
        assert info == json.loads(report.read_bytes())
        assert info["resourceCrc32"]["materials.xml"] and info["peakResidentBytes"]
        assert info["bake"][0]["rays"] and info["hsr"][0]["removed"]
        for rows, original, current in zip(json.loads(mask.read_bytes()), info["lods"], info["processed"]):
            assert sum(map(len, rows)) == original["triangles"]
            assert sum(map(sum, rows)) == original["triangles"] - current["triangles"]
        files = out.read_bytes(), mask.read_bytes(), icon.read_bytes()
        if threads == 1:
            reference = files
        assert files == reference
        print(threads, info["nifCrc32"], info["image"]["rgbaCrc32"], info["elapsedMs"], info["peakResidentBytes"])
    call(*build)
    assert out.read_bytes() == reference[0]
    dds = d / "test.dds"
    call("render", out, "--output", dds, "--preset", "Rocket")
    assert dds.read_bytes()[84:88] == b"DXT5"
    call(*build, "--icon", icon, "--preset", "bad", error="preset")
    call(*build, "--icon", icon, "--report", out, error="duplicate option")
    call(*build, "--icon", d / "other.png", "--preset", "Car")
    cfg.write_text("max_rays=1\n")
    call(*build, error="ray budget")
    assert out.read_bytes() == reference[0]
    if sys.platform == "linux":
        cfg.write_text("threads=1\npaths=1024\nbounces=64\n")
        proc = subprocess.Popen([exe,*build], cwd=d, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        time.sleep(.1)
        proc.send_signal(signal.SIGINT)
        stdout, stderr = proc.communicate(timeout=30)
        assert proc.returncode == 130 and not stdout and b"canceled" in stderr, (proc.returncode, stderr)
        assert out.read_bytes() == reference[0]
    assert not list(d.glob(".cop2-*"))
    if "Experimental:" in subprocess.check_output([exe, "--help"], text=True):
        hkx = d / "model.hkx"
        variants = set()
        for spec in ("# mesh", "collision_boxes=[[-3,0,-1,3,5,1]]",
                     "collision_boxes=[[-3,0,-1,-2,5,1],[2,0,-1,3,5,1]]"):
            cfg.write_text(spec)
            call(*build, "--collision", hkx)
            variants.add(hkx.read_bytes())
            assert out.read_bytes() == reference[0]
        assert len(variants) == 3
        cfg.write_text("collision_boxes=[[0,0,0,0,1,1]]")
        call(*build, "--collision", hkx, error="HKX")
        assert hkx.read_bytes() in variants and out.read_bytes() == reference[0]
    # A numeric ground equal to the computed bottom must classify every LOD
    # identically. The collision builder always receives the untouched model.
    ground_hkx = ["--collision", hkx] if "Experimental:" in subprocess.check_output([exe, "--help"], text=True) else []
    cfg.write_text('threads=2\nground="off"\n')
    plain_ground = call(*build, *ground_hkx)
    before = hkx.read_bytes() if ground_hkx else None
    assert out.read_bytes() == reference[0] and "groundHeight" not in plain_ground
    cfg.write_text('threads=2\nground="auto"\n')
    auto = call(*build, *ground_hkx)
    assert auto["groundHeight"] == auto["lods"][0]["min"][1]
    assert not ground_hkx or hkx.read_bytes() == before
    auto_files = mask.read_bytes(), out.read_bytes()
    cfg.write_text(f'threads=2\nground={auto["groundHeight"]}\n')
    call(*build)
    assert auto_files == (mask.read_bytes(), out.read_bytes())
    if args.dragon:
        cfg.write_text("threads=4\n")
        build[1] = root / "3724_lego_dragon_sculpture.lxfml"
        info = call(*build, "--icon", icon)
        print("Dragon", [m["triangles"] for m in info["processed"]], info["nifCrc32"],
              info["image"]["rgbaCrc32"], info["elapsedMs"], info["peakResidentBytes"])
