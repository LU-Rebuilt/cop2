"""Create an offline searchable report from a private corpus CSV. Keep its paths private."""
import argparse
from collections import Counter
import csv
from html import escape
import json
from pathlib import Path

cli=argparse.ArgumentParser(description=__doc__)
cli.add_argument("csv",type=Path)
cli.add_argument("out",type=Path)
args=cli.parse_args()
with args.csv.open(encoding="utf-8",newline="") as source:
    rows=list(csv.DictReader(source))
if not rows:
    cli.error("empty report")
statuses=Counter(r["status"] for r in rows)
rows.sort(key=lambda r:(r["status"]=="ok",r["source"].casefold()))
data=[[r["source"],r["format"],r["status"],r["error"] or r["warnings"],r["parts"],r["triangles"]]
      for r in rows]
stage=escape(rows[0]["stage"])
with args.out.open("x",encoding="utf-8") as page:
    page.write("""<!doctype html><html lang="en"><meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>COP2 · Model validation</title>
<style>
*{box-sizing:border-box}body{margin:3vw auto;width:min(94vw,1400px);font:15px/1.5 system-ui;
color:#f1f4f6;background:#111315}small{color:#ff9944;letter-spacing:.09em}
h1{font-size:34px;margin:12px 0}p{color:#afb7bf}nav{display:flex;gap:8px;flex-wrap:wrap}
input,select,button{font:inherit;color:inherit;background:#23272a;border:1px solid #4d555b;
padding:8px 14px;border-radius:6px;max-width:100%}input{flex:1;min-width:200px}
button{cursor:pointer}button:disabled{opacity:.4}section{display:flex;gap:10px;align-items:center;margin:20px 0}
table{border-collapse:collapse;width:100%;table-layout:fixed}td,th{text-align:left;
border-bottom:1px solid #3d464c;padding:12px;overflow-wrap:anywhere;vertical-align:top}
th{color:#99a5ae}td:first-child{width:40%}td:nth-child(2){color:#ffbc7e}
tr.ok td:nth-child(2){color:#82d1bd}td div{color:#93a0aa;font-size:13px}
tfoot{color:#99a5ae}td:last-child{font:13px/1.55 monospace}
</style><small>COP2 · LOCAL VALIDATION</small>""")
    page.write(f"<h1>{len(rows):,} models · {statuses['ok']:,} passed · {len(rows)-statuses['ok']:,} failed</h1>")
    page.write(f"<p>Stage <b>{stage}</b>. Each failure shows the first blocking diagnostic. Paths refer to the tested collection.</p>")
    page.write("""<nav><input id="q" aria-label="Search" placeholder="Search filenames, paths, part IDs or errors">
<select id="format" aria-label="Format"><option value="">All formats</option>""")
    for fmt in sorted({r["format"] for r in rows}):
        page.write("<option>"+escape(fmt)+"</option>")
    page.write('</select><select id="status" aria-label="Result"><option value="">All results</option><option value="!">Failures</option>')
    for status,count in statuses.most_common():
        page.write(f'<option value="{escape(status)}">{escape(status)} ({count:,})</option>')
    page.write("""</select></nav><section><button id="prev">Previous</button><button id="next">Next</button>
<span id="count" aria-live="polite"></span></section>
<table><colgroup><col style="width:40%"><col style="width:22%"><col></colgroup>
<thead><tr><th>Source</th><th>Result</th><th>Diagnostic or LOD triangle counts</th></tr></thead>
<tbody id="list"></tbody></table><script>const rows=""")
    page.write(json.dumps(data,ensure_ascii=True).replace("<",r"\u003c"))
    page.write(r""";
const el=s=>document.getElementById(s),size=50;let page=0;
function paint(){
 const q=el('q').value.toLowerCase(),fmt=el('format').value,s=el('status').value;
 const found=rows.filter(r=>(!fmt||r[1]===fmt)&&(!s||(s==='!'?r[2]!=='ok':r[2]===s))&&
    (!q||r.join(' ').toLowerCase().includes(q)));
 const start=page*size,part=found.slice(start,start+size);
 el('count').textContent=found.length?(start+1)+'–'+(start+part.length)+' of '+found.length:'No matches';
 el('prev').disabled=!page;el('next').disabled=start+size>=found.length;el('list').replaceChildren();
 for(const [source,ext,status,note,parts,tris] of part){
  const row=el('list').insertRow(),cell=row.insertCell(),location=document.createElement('div');
  cell.textContent=source.split(/[\\/]/).pop();location.textContent=source;cell.append(location);
  row.insertCell().textContent=status;const result=row.insertCell();
  if(status==='ok'){row.className='ok';result.textContent=(parts?parts+' parts  ':'')+tris}
  if(note&&note!=='[]'){let detail=document.createElement('div');detail.textContent=note;result.append(detail)}
 }
}
for(const key of ['q','format','status'])el(key).oninput=()=>{page=0;paint()};
el('next').onclick=()=>{page++;paint()};el('prev').onclick=()=>{page--;paint()};paint()
</script></html>""")
