"""Compare matched benchmark runs. Requires Pillow for PNG measurements."""
import argparse
import json
from pathlib import Path
from PIL import Image

p = argparse.ArgumentParser()
p.add_argument("reference", type=Path)
p.add_argument("candidate", type=Path)
p.add_argument("--require-identical", action="store_true")
args = p.parse_args()


def read(folder):
    rows = (json.loads(line) for line in (folder/"runs.jsonl").read_text().splitlines())
    return {r["tag"]: r for r in rows}


def faces(base, tag):
    return [bytes(face for mesh in level for face in mesh)
            for level in json.loads((base/(tag+".json")).read_bytes())]


def pixels(base, tag):
    with Image.open(base/(tag+".png")) as im:
        return im.convert("RGBA").tobytes()


reference = read(args.reference)
candidate = read(args.candidate)
if not candidate:
    raise SystemExit("no cases")
for tag, b in candidate.items():
    a = reference[tag]
    for key in ("sourceSha256", "resourceCrc32", "lods", "ranges"):
        if a[key] != b[key]:
            raise SystemExit(f"{tag} has differing {key}")
    result = dict(job=tag, ms=[round(a["wallMs"]), round(b["wallMs"])],
                  sameNif=a["nifSha256"] == b["nifSha256"])
    if "maskSha256" in a:
        old, new = [faces(path, tag) for path in (args.reference, args.candidate)]
        if list(map(len, old)) != list(map(len, new)):
            raise SystemExit(f"{tag} face identity mismatch")
        result["extraRemoved"] = [sum(x<y for x,y in zip(l,r)) for l,r in zip(old,new)]
        result["extraKept"] = [sum(x>y for x,y in zip(l,r)) for l,r in zip(old,new)]
        left, right = [pixels(path, tag) for path in (args.reference,args.candidate)]
        if len(left)!=len(right):
            raise SystemExit(f"{tag} resolution mismatch")
        delta = [abs(x-y) for x,y in zip(left,right)]
        result["silhouetteChanges"] = sum((x>=128)!=(y>=128) for x,y in zip(left[3::4],right[3::4]))
        result["meanRGBA"] = round(sum(delta)/len(delta),5)
        result["maxRGBA"] = max(delta)
    print(json.dumps(result))
    if args.require_identical and any(a.get(k)!=b.get(k) for k in ("nifSha256","maskSha256","iconSha256")):
        raise SystemExit(f"{tag} artifact mismatch")
