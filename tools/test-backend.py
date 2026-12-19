"""Backend selection and failure cleanup with a real effective client."""
import argparse
from pathlib import Path
import tempfile
import subprocess
import json

p = argparse.ArgumentParser()
p.add_argument("exe", type=Path)
p.add_argument("client", type=Path)
p.add_argument("--expect", choices=["gpu","unsupported","cpu-only"], required=True)
args = p.parse_args()
src = args.client/"res/BrickModels/newcontent/garden_picnicbench.lxfml"


def job(backend, extra="", failure=None):
    cfg.write_text(f'threads=2\nbackend="{backend}"\nground="auto"\n'+extra)
    previous = output.read_bytes() if output.exists() else None
    r = subprocess.run([args.exe, "build", src, "--client", args.client,
                        "--optimize", "--output", output, "--config", cfg, "--replace"],
                       capture_output=True, text=True, timeout=120)
    if failure:
        assert r.returncode and not r.stdout and failure in r.stderr, r
        assert output.read_bytes() == previous
        return
    assert r.returncode == 0, r.stderr
    report = json.loads(r.stdout)
    calls = report["dispatches"]
    assert len(calls)==6
    assert report["groundHeight"]==report["lods"][0]["min"][1]
    print(backend, calls[0]["backend"], calls[0]["reason"], report["elapsedMs"])
    return calls


with tempfile.TemporaryDirectory(prefix="cop2-backend-") as temp:
    output = Path(temp)/"out.nif"
    cfg = Path(temp)/"project.toml"
    assert all(c["backend"]=="cpu" for c in job("cpu"))
    original = output.read_bytes()
    assert all(c["backend"]=="cpu" and c["reason"] for c in job("auto"))
    assert original == output.read_bytes()
    # Exercise automatic fallback without requiring a giant asset. A long
    # path budget puts this small fixture above the auto crossover.
    forced = "paths=512\ngpu_memory_bytes=1\n"
    calls = job("auto", forced)
    assert all(c["backend"]=="cpu" and c["reason"] for c in calls)
    if args.expect=="gpu":
        assert "memory" in calls[0]["reason"]
        assert all(c["backend"]=="gpu" and c["device"] for c in job("gpu"))
        job("gpu","gpu_memory_bytes=1\n","memory budget")
        job("gpu","max_rays=1\n","ray budget")
    else:
        expected = "built without Vulkan" if args.expect=="cpu-only" else "GPU requires"
        assert expected in calls[0]["reason"]
        job("gpu", failure=expected)
    job("other", failure="backend expects")
    assert not list(Path(temp).glob(".cop2-*"))
