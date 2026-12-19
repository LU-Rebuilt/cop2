"""Preserve reports, masks and artifacts in a new, private run directory."""
import argparse
import hashlib
import json
import platform
import subprocess
from pathlib import Path
from time import perf_counter

p = argparse.ArgumentParser()
p.add_argument("exe", type=Path)
p.add_argument("client", type=Path)
p.add_argument("out", type=Path)
p.add_argument("--rocket", type=Path)
p.add_argument("--mixed", type=Path)
p.add_argument("--backend", choices=["cpu", "gpu", "auto"])
p.add_argument("--threads", type=int, nargs="+", default=[0, 4])
p.add_argument("--only", nargs="+")
p.add_argument("--repeat", type=int, default=1)
p.add_argument("--hardware", default=platform.processor())
a = p.parse_args()
timings = "--timings" in subprocess.check_output([a.exe,"--help"],text=True)
root = a.client / "res/BrickModels"
cases = dict(bench=root/"newcontent/garden_picnicbench.lxfml",
             three=root/"3littlebricks.lxf", plant=root/"audreyplant1.lxf",
             car=root/"rew_microscalecity_vehicle_car01.lxfml",
             rocket=a.rocket, mixed=a.mixed,
             dragon=root/"newcontent/3724_lego_dragon_sculpture.lxfml")
a.out.mkdir(parents=True, exist_ok=False)
def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()

with (a.out/"runs.jsonl").open("x") as log:
    for n in a.threads:
        cfg = a.out/f"{n}.toml"
        cfg.write_text(f"threads={n}\n" + (f'backend="{a.backend}"\n' if a.backend else ""))
        for name, source in cases.items():
            if not source or (a.only and name not in a.only):
                continue
            for opt in (False, True):
                for iteration in range(a.repeat):
                    tag = f"{name}-{n}-{'opt' if opt else 'plain'}-{iteration}"
                    base = a.out/tag
                    nif, icon, mask = [base.with_suffix(ext) for ext in [".nif",".png",".json"]]
                    cmd = [a.exe,"build",source,"--client",a.client,"--output",nif,"--config",cfg]
                    if opt:
                        cmd += ["--optimize","--mask",mask,"--icon",icon,"--preset",
                                name if name in ("car","rocket") else "BrickBuild"]
                        if name == "mixed":
                            cmd += ["--super-emissive"]
                    if timings:
                        cmd += ["--timings"]
                    start = perf_counter()
                    proc = subprocess.run(cmd, capture_output=True)
                    wall = (perf_counter()-start)*1000
                    if proc.returncode:
                        raise RuntimeError(proc.stderr.decode(errors="replace"))
                    r = json.loads(proc.stdout)
                    if timings:
                        r.update(json.loads(proc.stderr))
                    r.update(tag=tag, hardware=a.hardware, os=platform.system(),
                             wallMs=wall, sourceSha256=digest(source), nifSha256=digest(nif))
                    if opt:
                        r.update(maskSha256=digest(mask), iconSha256=digest(icon))
                    print(json.dumps(r), file=log, flush=True)
                    print(tag, round(wall), r["nifCrc32"], flush=True)
