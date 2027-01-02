"""Build data-only per-racer and per-course packs. Never uploads anything.

Preview is for local testing only and cannot be read by the online build.
A release build includes only explicitly reviewed IDs matched to a source hash.
"""
import argparse
import collections
import csv
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile
import zipfile
from zipfile import ZipFile

FORMAT = "ctr-unlimited-browser-v1"
LAYERED = "ctr-unlimited-browser-v2"
LEVELS = {1:"low", 2:"medium"}
LEGACY = "ctr-unlimited-pack-v1"
COMPACT = "ctr-unlimited-pack-v2"
COURSE = "ctr-unlimited-track-lzma-v1"
TAG = re.compile(r"packs-[a-z0-9][a-z0-9.-]{0,61}\Z")
NAME = re.compile(r"[a-zA-Z0-9][a-zA-Z0-9_-]{0,89}\Z")
ID = re.compile(r"[a-zA-Z0-9_:.-]{1,96}\Z")
COLUMNS = ["ID", "Game or track", "Content", "Category", "Credit", "Source", "Page terms", "Redistribution", "Review note", "Source ZIP", "Source SHA256"]
def require(ok, message):
    if not ok:
        raise ValueError(message)

def digest(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file,"sha256").hexdigest()

def read_data(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))

def fingerprint(group):
    """A decision covers all download levels of one roster."""
    levels=group.get("levels",[])
    if not levels:
        return group["sha256"]
    return hashlib.sha256("".join(t["sha256"] for t in levels+[group]).encode("ascii")).hexdigest()

def check_levels(group,sources):
    if "quality" not in group and "levels" not in group:
        return
    levels=group.get("levels")
    require(group.get("format")==COMPACT and group["kind"]=="characters" and group.get("quality")==3 and
            isinstance(levels,list) and len(levels)==2, "Incomplete quality selection")
    for i,part in enumerate(levels,1):
        file=group["file"][:-4]+"-"+LEVELS[i]+".zip"
        require(part.get("format")==COMPACT and part.get("quality")==i and "levels" not in part and
                part["file"]==file and file.lower() not in sources and NAME.fullmatch(file[len("characters-"):-4]) and
                part["kind"]==group["kind"] and part["title"]==group["title"] and
                part["count"]==len(part["entries"])==group["count"], "Invalid detail catalogue")
        sources.add(file.lower())
        for a,b in zip(group["entries"],part["entries"]):
            require(all(a[k]==b[k] for k in ("folder","id","name","credit")), "Racer differs between quality choices")

def source_records(library):
    keys = set()
    targets = set()
    sources = set()
    for group in read_data(library / "catalog.json"):
        kind = group["kind"]
        filename = group["file"]
        require(group.get("format", LEGACY) == LEGACY or (kind == "characters" and group.get("format") == COMPACT) or
                (kind == "tracks" and group.get("format") == COURSE and group["count"] == 1),
                "Unrecognized pack format")
        require(kind in ("characters","tracks") and filename.startswith(kind+"-") and
                filename.endswith(".zip") and NAME.fullmatch(filename[len(kind)+1:-4]), "Unexpected catalogue file")
        require(filename.lower() not in sources and group["count"]==len(group["entries"]) and group["count"]>0,
                "Duplicate ZIP or incorrect pack count")
        sources.add(filename.lower())
        check_levels(group,sources)
        for e in group["entries"]:
            item=(kind,e["folder"].lower())
            require(item not in targets, "Duplicate install path")
            targets.add(item)
            require(ID.fullmatch(e["id"]) and e["id"].lower() not in keys and NAME.fullmatch(e["folder"]), "Duplicate or unexpected ID")
            keys.add(e["id"].lower())
        yield group

def safe(value):
    text = str(value)
    if text.lstrip().startswith(("=","+","-","@")):
        return "'"+text
    return text

def audit_table(library, dest, sources):
    require(not dest.exists(), "Select a new review file. Existing decisions will be preserved.")
    info = {}
    if sources:
        info = {"saphi:"+str(s["id"]):s for s in read_data(sources)}
    count = 0
    with dest.open("x",encoding="utf-8-sig",newline="") as file:
        writer=csv.writer(file)
        writer.writerow(COLUMNS)
        for group in source_records(library):
            for row in group["entries"]:
                item=info.get(row["id"],{})
                data=[row["id"], group["title"], row["name"], group["kind"], row["credit"], item.get("url",""),
                      item.get("permission","Separate permission review"), "HOLD","",group["file"],fingerprint(group)]
                writer.writerow([safe(x) for x in data])
                count += 1
    print(count,"rows for review. No entries selected for distribution.")

def approvals(path):
    result={}
    with path.open(encoding="utf-8-sig",newline="") as f:
        rows=csv.DictReader(f)
        require(rows.fieldnames==COLUMNS,"Unexpected review sheet columns")
        for row in rows:
            if row["Redistribution"]!="APPROVED":
                continue
            require(row["Review note"].strip() and row["Credit"].strip() and row["ID"] not in result,
                    "Record the basis for redistribution, the credit and a unique content identity")
            result[row["ID"]]=row
    require(result,"No reviewed items. Nothing to stage.")
    return result

def add_bytes(archive, path, data):
    item=zipfile.ZipInfo(path)
    item.create_system=0
    item.external_attr=0x20
    archive.writestr(item,data,compress_type=zipfile.ZIP_DEFLATED,compresslevel=4)

def make_one(source, group, entry, files, target):
    """Keep the full dependency set for exactly one racer or course."""
    kind=group["kind"]
    prefix="assets/"+kind+"/"+entry["folder"]+"/"
    quality=group.get("quality",0)
    suffix="-"+LEVELS[quality] if quality in LEVELS else ""
    require(NAME.fullmatch(entry["folder"]+suffix), "Individual pack name too long")
    key=kind+"-"+entry["folder"]+suffix
    require(files and all(f["path"].startswith(prefix) for f in files),"Source file set mismatch")
    requested={f["path"][len(prefix):] for f in files}
    required={"character.ini","icon/pixels.bin","icon/palette.bin","models/hi.ctr","models/med.ctr"} if kind=="characters" else {"track.ini","track.lev","track.vrm","track.rai"}
    form = group.get("format", LEGACY)
    if form == COMPACT:
        require(kind == "characters", "Only characters can use a texture bank")
        if "models/med.ctr" not in requested:
            ini = source.read(prefix + "character.ini")
            require(re.search(rb"(?m)^[ \t]*med[ \t]*=[ \t]*models/hi\.ctr[ \t]*\r?$", ini),
                    "Missing medium model without an alias")
            required.remove("models/med.ctr")
        if quality:
            required.update({"models/detail.ctq","models/shared.ctb"})
        if any(f.get("originalBytes") for f in files):
            required.add("models/shared.ctb")
    require(required <= requested,"Missing dependencies for "+entry["name"])
    for name in requested:
        require(".." not in name and "\\" not in name and not name.startswith("/") and
                ((form == COMPACT and (name == "models/shared.ctb" or quality and name == "models/detail.ctq")) or
                 re.fullmatch(r"(?:character\.ini|icon/(?:pixels|palette)\.bin|models/(?:hi|med|low|podium_(?:win|lose)(?:_2)?|twin)\.ctr|audio/[A-Za-z0-9_-]{1,90}\.(?:xa|sfx))",name)
                 if kind=="characters" else re.fullmatch(r"(?:track\.(?:ini|lev|vrm|ctv|rai)|preview\.jpg)",name)),
                "Non-pack content in "+entry["name"])
    manifest={"format":form,"kind":kind,"pack":key,"title":entry["name"],"entries":[entry],"files":files}
    if quality:
        manifest["quality"]=quality
    dest=target/(key+".zip")
    require(not dest.exists(),"Duplicate output in "+entry["name"])
    if form == COURSE:
        require(group["count"] == 1 and group["file"] == dest.name, "Unexpected course filename")
    if group["count"]==1 and group["file"]==dest.name:
        shutil.copyfile(source.filename,dest)
    else:
        with ZipFile(dest,"x",compression=zipfile.ZIP_DEFLATED,compresslevel=4) as z:
            for m in files:
                record=source.getinfo(m["path"])
                require(record.file_size==m["bytes"] and 0<m["bytes"]<=512*1024*1024,"File size mismatch")
                info=zipfile.ZipInfo(m["path"])
                info.create_system=0
                info.external_attr=0x20
                info.compress_type=zipfile.ZIP_DEFLATED
                hasher=hashlib.sha256()
                with source.open(record) as inp,z.open(info,"w") as out:
                    while chunk:=inp.read(1024*1024):
                        hasher.update(chunk)
                        out.write(chunk)
                require(hasher.hexdigest()==m["sha256"],"File fingerprint mismatch")
            add_bytes(z,"packs/"+key+".json",json.dumps(manifest,sort_keys=True).encode("ascii"))
    result=dict(file=dest.name,title=group["title"],kind=kind,size=dest.stat().st_size,
                installed=sum(m["bytes"] for m in files),entries=[entry.copy()],count=1,sha256=digest(dest))
    if form in (COMPACT, COURSE):
        result["format"]=form
    if quality:
        result["quality"]=quality
    return result

def add_preview(source, group, record, index):
    kind=group["kind"]
    item=record["entries"][0]
    prefix="assets/"+kind+"/"+item["folder"]+"/"
    if kind=="characters":
        for relative in ("icon/pixels.bin","icon/palette.bin"):
            add_bytes(index,prefix+relative,source.read(prefix+relative))
        text=source.read(prefix+"character.ini").decode("utf-8-sig")
        for field in ("team","engine"):
            match=re.search("(?mi)^"+field+r"[ \t]*=[ \t]*([^\r\n]+)",text)
            item[field]=match[1].strip() if match else ""
    else:
        if prefix+"preview.jpg" in source.namelist():
            add_bytes(index,prefix+"preview.jpg",source.read(prefix+"preview.jpg"))
        item["plan"]=prefix+"track.rai" in source.namelist()

def release(library, output, tag, review, only):
    require(TAG.fullmatch(tag) and ".." not in tag, "Use a versioned tag such as packs-2027.01.1")
    approved = approvals(review) if review else None
    groups=list(source_records(library))
    chosen=set(only) if only else set(approved) if approved is not None else {r["id"] for g in groups for r in g["entries"]}
    require(0<len(chosen)<=999,"Each GitHub release can hold at most 999 packs plus the index")
    all_entries={e["id"]:(g,e) for g in groups for e in g["entries"]}
    require(chosen <= all_entries.keys(),"Unknown ID in the requested set")
    if approved is not None:
        require(chosen <= approved.keys(),"Every requested item must have a completed review.")
        for key in chosen:
            g,e=all_entries[key]
            decision=approved[key]
            require(decision["Source SHA256"]==fingerprint(g) and decision["Source ZIP"]==g["file"] and
                    decision["Credit"]==safe(e["credit"]) and decision["Content"]==safe(e["name"]) and
                    decision["Game or track"]==safe(g["title"]) and decision["Category"]==g["kind"],
                    "Review changed content before staging "+e["name"])
    require(not output.exists(),"Choose a fresh output folder so old assets cannot be included.")
    output.parent.mkdir(parents=True,exist_ok=True)
    # Only a complete snapshot becomes the requested folder. The local source,
    # review sheet and previous releases are never overwritten.
    with tempfile.TemporaryDirectory(prefix=".preparing-",dir=output.parent) as scratch:
        temp=Path(scratch)/"release"
        temp.mkdir()
        stage(library,temp,tag,groups,chosen,approved is not None)
        require(not output.exists(),"Destination created during staging. Try a new name.")
        temp.rename(output)
    print("Output remains local. Verify all ZIPs with Install Packs.exe --verify before any release.")

def stage_variant(library, output, group, selected, index=None):
    path=library/group["file"]
    require(path.stat().st_size==group["size"] and digest(path)==group["sha256"],"Unverified input: "+group["file"])
    with ZipFile(path) as src:
        manifest=json.loads(src.read("packs/"+path.stem+".json"))
        require(manifest["format"]==group.get("format",LEGACY) and manifest["kind"]==group["kind"] and
                manifest.get("quality",0)==group.get("quality",0) and manifest["entries"]==group["entries"] and
                manifest["pack"]==path.stem, "Manifest mismatch")
        names=src.namelist()
        require(len(names)==len(manifest["files"])+1 and
                set(names)=={m["path"] for m in manifest["files"]}|{"packs/"+path.stem+".json"},
                "Archive layout mismatch")
        by_folder=collections.defaultdict(list)
        for member in manifest["files"]:
            by_folder[member["path"].split("/",3)[2]].append(member)
        result={}
        for entry in group["entries"]:
            if entry["id"] not in selected:
                continue
            pack=make_one(src,group,entry,by_folder[entry["folder"]],output)
            if index is not None:
                add_preview(src,group,pack,index)
            result[entry["id"]]=pack
        return result

def stage(library,output,tag,groups,chosen,reviewed):
    records=[]
    index_path=output/"pack-index.zip"
    layered=False
    with ZipFile(index_path,"x") as index:
        for group in groups:
            selected={r["id"] for r in group["entries"] if r["id"] in chosen}
            if not selected:
                continue
            main=stage_variant(library,output,group,selected,index)
            for level in group.get("levels",[]):
                # Each level gets its own pinned release. Keep the main release
                # under the existing asset limit even with the full roster.
                layered=True
                slot=LEVELS[level["quality"]]
                target=output/slot
                target.mkdir(exist_ok=True)
                options=stage_variant(library,target,level,selected)
                for key,pack in main.items():
                    pack.setdefault("levels",[]).append(options[key])
            records.extend(main.values())
            chosen.difference_update(main)
            print(group["title"],len(selected),flush=True)
        require(not chosen,"Some IDs are missing from this catalogue")
        listing={"format":LAYERED if layered else FORMAT,"channel":"reviewed" if reviewed else "private",
                 "tag":tag,"packs":records}
        add_bytes(index,"catalog.json",json.dumps(listing,sort_keys=True,separators=(",",":")).encode("ascii"))
    print("Index",index_path.stat().st_size,"bytes |",len(records),"items |",
          sum(t["size"] for r in records for t in [r]+r.get("levels",[])),"bytes of data")

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library",type=Path)
    action=parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--review-sheet",type=Path)
    action.add_argument("--private-preview",action="store_true")
    action.add_argument("--approved-sheet",type=Path)
    parser.add_argument("--source-notes",type=Path)
    parser.add_argument("--output",type=Path)
    parser.add_argument("--tag",default="packs-preview")
    parser.add_argument("--only",nargs="+")
    args=parser.parse_args()
    if args.review_sheet:
        return audit_table(args.library,args.review_sheet,args.source_notes)
    if not args.output:
        parser.error("Specify a new folder via --output.")
    if args.approved_sheet and args.tag=="packs-preview":
        parser.error("Give the reviewed snapshot a unique --tag.")
    release(args.library,args.output,args.tag,args.approved_sheet,args.only)
if __name__=="__main__":
    try:main()
    except (OSError,ValueError,KeyError,zipfile.BadZipFile) as e:sys.exit(str(e))
