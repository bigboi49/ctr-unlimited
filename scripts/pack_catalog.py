"""Write a searchable, self-contained HTML index for a local pack directory."""
import argparse
from html import escape
import json
from pathlib import Path
import re
from zipfile import ZipFile


def size(n):
    if n >= 1024**3:
        return f"{n / 1024**3:.2f} GiB"
    if n >= 1024**2:
        return f"{n / 1024**2:.1f} MiB"
    return f"{n / 1024:.0f} KiB"


def row(base, record, rank):
    filename = record["file"]
    group = record["kind"]
    if group not in ("tracks", "characters") or not re.fullmatch(group + r"-[a-z0-9-]+\.zip", filename):
        raise ValueError("Unsafe download name")
    if not re.fullmatch(r"[a-f0-9]{64}", record["sha256"]):
        raise ValueError("Invalid checksum")
    levels = record.get("levels", [])
    if levels:
        if len(levels) != 2 or group != "characters" or record.get("quality") != 3:
            raise ValueError("Unexpected quality options")
        for n, label in enumerate(("low", "medium")):
            alt = levels[n]
            if (alt.get("file") != filename[:-4] + "-" + label + ".zip" or alt.get("quality") != n+1 or
                    not re.fullmatch(r"[a-f0-9]{64}", alt["sha256"])):
                raise ValueError("Unexpected quality file")
    title = escape(record["title"])
    entries = record["entries"]
    if group == "tracks":
        with ZipFile(base / filename) as archive:
            plan = any(name.endswith("/track.rai") for name in archive.namelist())
        hint = "Learned AI route" if plan else "Standard navigation"
        names = ""
    else:
        hint = f'{len(entries)} racer' + ("s" if len(entries) != 1 else "")
        names = '<p class="names">' + " · ".join(escape(v) for v in sorted(
            [x["name"] for x in entries], key=str.casefold)) + "</p>"
    credits = " · ".join(sorted({escape(e["credit"]) for e in entries if e.get("credit")}))
    keyword = title + " " + " ".join(escape(v["name"]) for v in entries)
    choices = levels+[record]
    def variants(content):
        if not levels:
            return content(record)
        return "".join(f'<span data-quality="{n}"{"" if n == 2 else " hidden"}>{content(obj)}</span>'
                       for n, obj in enumerate(choices, 1))
    def download(obj):
        label = ["", "Low", "Medium", "High"][obj.get("quality", 0)]
        return (f'<a class="get" download href="{obj["file"]}" aria-label="Download {title} {label} ZIP">'
                f'{size(obj["size"])} <span aria-hidden="true">↓</span></a>')
    installed = variants(lambda o: size(o["installed"]) + " installed")
    checksum = variants(lambda o: o["sha256"])
    return f'''<article data-kind="{group}" data-search="{keyword}">
<span class="index" aria-hidden="true">{rank:02}</span>
<div class="main"><h2>{title}</h2><p class="meta">{hint} <i></i> {installed}</p>
<details><summary>{"Racers and details" if names else "Track details"}</summary>
{names}<p>{credits}</p><p class="sha">SHA-256 <code>{checksum}</code></p></details></div>
<div>{variants(download)}</div>
</article>'''


PAGE = """<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; base-uri 'none'; form-action 'none'">
<title>CTR Funlimited · Pack library</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#101926;color:#f3f5fa;font:16px/1.5 "Segoe UI",system-ui,sans-serif}
header,main,footer{width:min(100% - 40px,970px);margin:auto}header{padding:40px 0 28px}
.brand{display:flex;align-items:center;gap:12px;font-weight:900;letter-spacing:.12em;font-size:.84rem;text-transform:uppercase;color:#ffc44c}
.check{width:54px;height:27px;transform:skew(-16deg);background:repeating-conic-gradient(#ffbf38 0 25%,transparent 0 50%) 0 0 /18px 18px}
h1{font:italic 900 clamp(2.5rem,6vw,4.6rem)/1.13 "Arial Black",system-ui,sans-serif;letter-spacing:-.05em;margin:15px 0 7px}
p{margin:0 0 .45rem}header p{max-width:70ch;color:#c9d6e8}.hint{font-size:.9rem;color:#9cb3cf}strong{color:#fff}
nav{display:flex;align-items:center;gap:4px;flex-wrap:wrap;padding:14px 0;background:#101926;position:sticky;top:0;z-index:2}
button,input{font:inherit;color:inherit;border:none;border-radius:5px}button{font-weight:650;cursor:pointer;background:transparent;padding:9px 14px}
button[aria-pressed=true],a.get:hover{color:#091827;background:#ffc44c}button:hover{background-color:#263c55}
input{margin-left:auto;background:#1f3047;padding:10px 15px;width:min(340px,100%)}input::placeholder{color:#adc0d8}
:focus-visible{outline:3px solid #82dcff;outline-offset:3px}
#count{font-variant-numeric:tabular-nums;font-size:.9rem;color:#aec2db;padding:5px 0 12px}
article{display:grid;grid-template-columns:44px minmax(0,1fr) auto;gap:14px;align-items:start;border-top:1px solid #34425a;padding:20px 0}
[hidden]{display:none!important} .levels{display:flex;align-items:center;gap:6px;margin:14px 0;flex-wrap:wrap}.levels span{color:#aec2db;font-size:.9rem}.levels button{padding:6px 12px}.levels button[aria-pressed=true]{background:#72dfc8}h2{font-weight:740;line-height:1.25;letter-spacing:-.02em;font-size:1.28rem;margin:0}
.index{font:italic 700 20px/1.25 Consolas,monospace;color:#718da9}.meta{display:flex;gap:11px;align-items:center;color:#aec2db;font-size:.92rem;margin-top:4px}
i{background:#ffba43;border-radius:50%;width:4px;height:4px;flex-shrink:0}article[data-kind=tracks] i{background:#5de2ca}
.get{white-space:nowrap;display:flex;align-items:center;gap:15px;color:#fff;text-decoration:none;background:#263b55;font-weight:700;border-radius:6px;line-height:1.4;padding:8px 15px}
.get span{font-size:1.3rem}details{font-size:.9rem;color:#c9d6e8}summary{color:#7ecbff;cursor:pointer;width:fit-content}details p{margin-top:8px}.sha{color:#a5bad3;font-size:.78rem;overflow-wrap:anywhere}
footer{border-top:1px solid #34425a;margin-bottom:38px;color:#a5bad3;font-size:.9rem;padding-top:18px}footer a{color:#a8dcff}
@media(max-width:700px){header{padding:24px 0 14px}nav{position:static}input{width:100%;margin:7px 0 0}article{grid-template-columns:minmax(0,1fr) auto;gap:9px}.index{display:none}button{padding:9px 10px}.get{font-size:.84rem;gap:6px;padding:8px}h2{font-size:1.07rem}.meta{font-size:.81rem;flex-wrap:wrap;gap:6px}}
</style></head><body><header>
<div class="brand"><span class="check"></span>CTR Funlimited</div>
<h1>Pack library</h1>
<p>@@NUM@@</p>
@@LEVELS@@
<p>Close the game, open <strong>Install Packs.exe</strong> and choose your ZIPs together. Restart to play.</p>
<p class="hint">@@NOTICE@@</p></header>
<main><nav aria-label="Browse the library">
<button type="button" aria-pressed="true" data-pick="all">All</button>
<button type="button" aria-pressed="false" data-pick="characters">Racers</button>
<button type="button" aria-pressed="false" data-pick="tracks">Tracks</button>
<input type="search" id="filter" aria-label="Find a racer, game or track" placeholder="Find a racer, game or track"></nav>
<div role="status" id="count"></div>
<section>@@ROWS@@</section></main>
<footer>Original game data required. Check a file with <a href="SHA256SUMS" download>SHA256SUMS</a>.
Only install packs you trust.</footer>
<script>
const levels=[...document.querySelectorAll('button[data-level]')];
levels.forEach(b=>b.addEventListener('click',()=>{
 levels.forEach(o=>o.setAttribute('aria-pressed',String(o===b)));
 document.querySelectorAll('[data-quality]').forEach(o=>o.hidden=o.dataset.quality!==b.dataset.level);
}));
const tabs=[...document.querySelectorAll('button[data-pick]')],rows=[...document.querySelectorAll('article')];
const box=document.querySelector('#filter'),statusText=document.querySelector('#count');
let section='all';
function update(){
 const key=box.value.toLocaleLowerCase().trim();
 const match=row=>(section==='all'||row.dataset.kind===section)&&row.dataset.search.toLocaleLowerCase().includes(key);
 let n=0;
 rows.forEach(row=>{row.hidden=!match(row);if(!row.hidden)n++;});
 statusText.textContent=n===0?'No matches here. Try All or clear the search.':n+(n===1?' pack':' packs');
}
tabs.forEach(t=>t.addEventListener('click',()=>{
 section=t.dataset.pick;tabs.forEach(o=>o.setAttribute('aria-pressed',String(o===t)));update();
 window.scrollTo(0,0);
}));
box.addEventListener('input',update);update();
</script></body></html>
"""


def catalog(base, local=True):
    data = json.loads((base / "catalog.json").read_text(encoding="utf8"))
    data.sort(key=lambda r: (r["kind"], r["title"].casefold()))
    groups = {k: sum(r["count"] for r in data if r["kind"] == k) for k in ("characters", "tracks")}
    summary = (f'{groups["characters"]} racers and {groups["tracks"]} tracks. '
               f'{size(sum(r["size"] for r in data))} to download everything, '
               f'{size(sum(r["installed"] for r in data))} installed.')
    selector = ""
    if any(r.get("levels") for r in data):
        summary = f'{groups["characters"]} racers and {groups["tracks"]} tracks. '
        for n in range(1, 4):
            variant = [(r.get("levels", []) + [r])[n-1] if r.get("levels") else r for r in data]
            summary += (f'<span data-quality="{n}"{"" if n == 2 else " hidden"}>'
                        f'{size(sum(r["size"] for r in variant))} for all packs, '
                        f'{size(sum(r["installed"] for r in variant))} installed.</span>')
        selector = """<div class="levels" role="group" aria-label="Racer model quality">
<strong>Model quality</strong>
<button data-level="1" aria-pressed="false">Low</button>
<button data-level="2" aria-pressed="true">Medium</button>
<button data-level="3" aria-pressed="false">High</button>
<span data-quality="1" hidden>Low only</span>
<span data-quality="2">Includes Low</span>
<span data-quality="3" hidden>Includes Medium and Low</span></div>"""
    notice = "Local preview. Keep these files private until distribution rights are confirmed." if local else ""
    rows = "\n".join(row(base, record, i) for i, record in enumerate(data, 1))
    page = PAGE.replace("@@NUM@@", summary).replace("@@LEVELS@@", selector)
    page = page.replace("@@NOTICE@@", notice).replace("@@ROWS@@", rows)
    (base / "index.html").write_text(page, encoding="utf8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--cleared", action="store_true", help="Omit the private preview notice on cleared collections")
    args = parser.parse_args()
    catalog(args.directory, not args.cleared)
