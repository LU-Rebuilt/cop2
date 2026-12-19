"""Exercise CLI output plans with a private client and a disposable copy of a source."""
from pathlib import Path
import shutil
import json
import subprocess
import sys
import tempfile

exe, client = (Path(s).resolve() for s in sys.argv[1:])
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    dest = root / "elsewhere"
    dest.mkdir()
    source = root / "Brick.v2.LXF"
    shutil.copyfile(client/"res/BrickModels/3littlebricks.lxf", source)
    original = source.read_bytes()

    def run(*args, fails=False):
        p = subprocess.run([exe, "build", source.name, "--client", client, *args],
                           cwd=root, capture_output=True)
        assert (p.returncode != 0) == fails, p.stderr
        if not fails:
            return json.loads(p.stdout)

    run("--collision", "--icon", "--report", "--hsr", "--mask")
    for suffix in (".nif", ".hkx", ".dds", ".report.json", ".mask.json"):
        assert (root/("Brick.v2"+suffix)).stat().st_size
    run("--output-dir", dest, "--icon", "test.png", "--report", "--collision", "custom.hkx")
    for f in (dest/"Brick.v2.nif", dest/"Brick.v2.report.json", root/"test.png", root/"custom.hkx"):
        assert f.stat().st_size
    run("--output", "custom.nif", "--report", "custom.nif", fails=True)
    run("--output", "custom.nif", "--report", "CUSTOM.nif", fails=True)
    run("--output", "custom.nif", "--report", source, "--replace", fails=True)
    run("--output", "custom.nif", "--icon", "test.png", fails=True)
    assert not (root/"custom.nif").exists()
    assert source.read_bytes() == original
    run("--comparison", fails=True)
    run("--hsr", "--comparison", "sheet.jpg", fails=True)
    run("--optimize", "--replace", "--icon")
    regular = [(root/("Brick.v2"+s)).read_bytes() for s in (".nif", ".dds")]
    r=run("--optimize", "--replace", "--icon", "--comparison")["comparison"]
    assert r["removed"] == r["before"] - r["after"]
    assert abs(r["reductionPercent"] - r["removed"]*100/r["before"]) < 1e-6
    assert (root/"Brick.v2.comparison.png").is_file()
    assert regular == [(root/("Brick.v2"+s)).read_bytes() for s in (".nif", ".dds")]
    run("--hsr", "--replace", "--comparison", dest/"cross.png", "--preset", "Car")
    assert (dest/"cross.png").is_file()
    assert not list(root.rglob(".cop2-*"))
    print("Output names, overrides and failure cleanup passed")
