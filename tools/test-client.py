"""Integration tests against a local Wonderland deployment. No client files are modified."""
import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

parser = argparse.ArgumentParser()
parser.add_argument("exe", type=Path)
parser.add_argument("client", type=Path)
args = parser.parse_args()
root = args.client.resolve() / "res" / "BrickModels"


def run(*params, fail=False):
    p = subprocess.run([args.exe.resolve(), *params], capture_output=True, text=True)
    if fail:
        if not p.returncode or p.stdout or not p.stderr:
            raise AssertionError((params, p.returncode, p.stdout, p.stderr))
        return p.stderr
    if p.returncode:
        raise RuntimeError(p.stderr)
    return json.loads(p.stdout)


with TemporaryDirectory(prefix="cop2-") as tmp:
    d = Path(tmp)
    out = d / "model.nif"
    report = d / "stats.json"
    config = d / "input.toml"
    config.write_text('ranges = [0, 40, 90, 1200]', encoding="utf-8")
    for source, parts, totals in [
        ("3littlebricks.lxf", 3, None),
        ("audreyplant1.lxf", 19, None),
        ("newcontent/garden_picnicbench.lxfml", 3, [724,500,276]),
        ("newcontent/3724_lego_dragon_sculpture.lxfml", 1534, [522506,365306,190996]),
    ]:
        cmd = ["build", root / source, "--client", args.client, "--output", out, "--report", report,
               "--config", config]
        data = run(*cmd, "--replace")
        assert data == json.loads(report.read_bytes())
        assert data["parts"] == parts and data["ranges"] == [0,40,90,1200]
        assert all(data["shapes"]) and len(data["shapes"]) == 3
        if totals:
            assert [lod["triangles"] for lod in data["lods"]] == totals
        content = out.read_bytes()
        assert content.startswith(b"Gamebryo File Format") and len(content) == data["nifBytes"]
        assert "exists" in run(*cmd, fail=True)
        run(*cmd, "--replace")
        assert out.read_bytes() == content
        print(source, data["shapes"], data["nifCrc32"])
    error = run("build", root / "newcontent/40335_space_rocket_ride.lxfml", "--client", args.client,
                "--output", out, "--replace", fail=True)
    assert "missing designs" in error and "24201" in error and "15573" not in error
    assert out.read_bytes() == content
    assert not list(d.glob(".cop2-*"))
    print("Missing-design refusal protected previous output")
