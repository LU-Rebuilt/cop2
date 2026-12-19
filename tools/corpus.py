"""Run private model collections in isolated directories. Only the CSV and summary persist."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("exe", type=Path)
p.add_argument("client",type=Path)
p.add_argument("report",type=Path)
p.add_argument("roots",type=Path,nargs="+")
p.add_argument("--stage",choices=["inventory","parse","resolve","plain","optimized"],default="plain")
p.add_argument("--jobs",type=int,default=1)
p.add_argument("--formats",nargs="+",default=["lxfml","lxf","ldr","mpd"])
p.add_argument("--mapping",type=Path)
args=p.parse_args()
formats={"."+s.lower().lstrip(".") for s in args.formats}
for root in args.roots:
    if not root.exists():
        p.error(f"missing corpus {root}")
models=sorted({f for root in args.roots for f in ([root] if root.is_file() else root.rglob("*"))
               if f.suffix.lower() in formats and f.is_file()})
if not models:
    p.error("no matching files")

def examine(f):
    row=dict(source=str(f),format=f.suffix.lower(),status="ok",stage=args.stage)
    try:
        row["bytes"]=f.stat().st_size
        if args.stage=="inventory":
            return row
        with tempfile.TemporaryDirectory() as t:
            build=args.stage in ("plain","optimized")
            cmd=[args.exe,"build" if build else "inspect",f]
            if args.stage!="parse":
                cmd+=["--client",args.client]
            if args.mapping and f.suffix.lower() in (".ldr",".mpd",".dat"):
                cmd+=["--mapping",args.mapping]
            if build:
                cmd+=["--output-dir",t]
            if args.stage=="optimized":
                cmd+=["--optimize","--comparison"]
            result=subprocess.run(cmd,capture_output=True)
            if result.returncode:
                message=result.stderr.decode(errors="replace").removeprefix("cop2: ").strip()
                row["error"]=message or f"exit {result.returncode}"
                cause=row["error"].split(" -> ")[-1]
                cause=re.sub(r"^LOD\d+ part \d+ design \d+: |^<source>.*?:\d+: ","",cause)
                row["status"]=re.split(r"[:(]|\s\d|\s(?:on|for|at)\s",cause,maxsplit=1)[0].strip()[:80]
                for category in ("missing part transformation","unresolved color","duplicate or ambiguous MPD section",
                                 "raw geometry","unsupported decoration","unknown material","missing transform"):
                    if category in cause:
                        row["status"]=category
                        break
                return row
            data=json.loads(result.stdout)
            for k in ("versionMajor","bricks","parts","designs","decoratedParts","multiBoneParts","elapsedMs",
                      "nifCrc32","warnings","comparison"):
                row[k]=data.get(k,"")
            row["triangles"]=[v["triangles"] for v in data.get("lods",[])]
            if args.stage=="optimized":
                row["sheetSHA256"]=hashlib.sha256(next(Path(t).glob("*.comparison.png")).read_bytes()).hexdigest()
    except (OSError,ValueError,KeyError,StopIteration) as e:
        row.update(status="harness error",error=str(e))
    return row

statuses=Counter()
missing=Counter()
with args.report.open("x",encoding="utf-8",newline="") as file, ThreadPoolExecutor(args.jobs) as pool:
    writer=csv.DictWriter(file,"source format bytes stage status versionMajor bricks parts designs decoratedParts multiBoneParts triangles elapsedMs nifCrc32 comparison sheetSHA256 warnings error".split())
    writer.writeheader()
    for n,row in enumerate(pool.map(examine,models),1):
        writer.writerow(row)
        statuses[row["status"]]+=1
        message=row.get("error","")
        for design,count in re.findall(r"(\d+)\((\d+),",message):
            missing[design]+=int(count)
        for item in set(re.findall(r"[\w.-]+\.dat\b",message.lower(),re.I)):
            missing[item.lower()]+=1
        if n%100==0:
            file.flush()
            print(n,len(models),statuses["ok"],flush=True)
summary=dict(models=len(models),outcomes=dict(statuses.most_common()),reportedMissing=dict(missing.most_common()))
args.report.with_suffix(args.report.suffix+".json").write_text(json.dumps(summary,indent=2),encoding="utf-8")
print("models",len(models),"outcomes",statuses.most_common(6),"reported missing",missing.most_common(10))
if statuses["harness error"]:
    raise SystemExit(1)
