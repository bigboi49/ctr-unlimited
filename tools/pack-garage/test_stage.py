"""Use tiny in-memory fixture data and isolated directories. Never uses a real game."""
import contextlib
import csv
import hashlib
import io
import json
from pathlib import Path
import tempfile
import unittest
import zipfile
import stage_library as stage


class LocalReview(unittest.TestCase):
    def setUp(self):
        work=tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        root=Path(work.name)
        self.lib=root/'source'
        self.lib.mkdir()
        self.sheet=root/'review.csv'
        self.dest=root/'output'
        self.build_fixture('east')
        self.build_fixture('west')
        with contextlib.redirect_stdout(io.StringIO()):
            stage.audit_table(self.lib,self.sheet,None)
        with self.sheet.open(encoding='utf-8-sig',newline='') as f:
            self.rows=list(csv.DictReader(f))
        self.assertEqual([x['Redistribution'] for x in self.rows],['HOLD','HOLD'])

    def build_fixture(self,side,form=stage.LEGACY):
        folder="fixture-"+side
        tag="tracks-"+folder
        record=dict(id="test:"+side,name=side,folder=folder,credit="Test fixture")
        zfile=self.lib/(tag+".zip")
        members=[]
        with zipfile.ZipFile(zfile,'x') as z:
            for n in ("track.ini","track.lev","track.vrm","track.rai"):
                data=("Synthetic fixture "+side+" "+n).encode()
                path="assets/tracks/"+folder+"/"+n
                members.append(dict(path=path,bytes=len(data),sha256=hashlib.sha256(data).hexdigest()))
                method=zipfile.ZIP_LZMA if form==stage.COURSE and n!="track.ini" else zipfile.ZIP_DEFLATED
                z.writestr(path,data,compress_type=method)
            z.writestr("packs/"+tag+".json",json.dumps(dict(format=form,
                kind="tracks",entries=[record],pack=tag,title=side,files=members)))
        catalogue=self.lib/'catalog.json'
        items=json.loads(catalogue.read_text()) if catalogue.exists() else []
        items.append(dict(kind='tracks',title=side,count=1,file=zfile.name,format=form,
                          sha256=stage.digest(zfile),size=zfile.stat().st_size,entries=[record]))
        catalogue.write_text(json.dumps(items))

    def write(self):
        with self.sheet.open('w',encoding='utf-8',newline='') as f:
            w=csv.DictWriter(f,fieldnames=stage.COLUMNS)
            w.writeheader()
            w.writerows(self.rows)

    def approved(self):
        self.rows[0].update({"Redistribution":"APPROVED","Review note":"Generated test data"})
        self.write()

    def runstage(self,only=None):
        with contextlib.redirect_stdout(io.StringIO()):
            stage.release(self.lib,self.dest,'packs-fixture',self.sheet,only)

    def blocked(self,only=None):
        with self.assertRaises(ValueError):
            self.runstage(only)
        self.assertFalse(self.dest.exists())

    def test_level_integrity(self):
        # A review must cover every downloadable variant, including lower files.
        entry=dict(folder='example', name='Test racer', id='qa:racer', credit='Tests')
        base=dict(kind='characters', title='Example', count=1, format=stage.COMPACT, entries=[entry])
        group=dict(base, quality=3, file='characters-example.zip', sha256='1'*64, levels=[
            dict(base, quality=1, file='characters-example-low.zip', sha256='2'*64),
            dict(base, quality=2, file='characters-example-medium.zip', sha256='3'*64)])
        index=self.lib/'catalog.json'
        index.write_text(json.dumps([group]))
        self.assertEqual(list(stage.source_records(self.lib)),[group])
        fingerprint=stage.fingerprint(group)
        group['levels'][0]['sha256']='4'*64
        self.assertNotEqual(stage.fingerprint(group),fingerprint)
        for change in ({'quality':1},{'file':'../other.zip'},{'entries':[dict(entry,id='qa:other')]},
                       {'entries':[dict(entry,credit='Someone else')]},{'levels':[]}):
            changed=dict(group,levels=[group['levels'][0],dict(group['levels'][1],**change)])
            index.write_text(json.dumps([changed]))
            with self.assertRaises(ValueError):
                list(stage.source_records(self.lib))
        group['levels'].pop()
        index.write_text(json.dumps([group]))
        with self.assertRaises(ValueError):
            list(stage.source_records(self.lib))

    def test_compact_track_keeps_original_zip(self):
        self.build_fixture("compact",stage.COURSE)
        stage.release(self.lib, self.dest, "packs-fixture", None, ["test:compact"])
        path="tracks-fixture-compact.zip"
        self.assertEqual((self.lib/path).read_bytes(), (self.dest/path).read_bytes())
        with zipfile.ZipFile(self.dest/"pack-index.zip") as z:
            record=json.loads(z.read("catalog.json"))["packs"][0]
            self.assertEqual(record["format"], stage.COURSE)
            self.assertEqual(record["sha256"],stage.digest(self.dest/path))

    def test_all_held(self):
        self.blocked()

    def test_missing_reason(self):
        self.rows[0]["Redistribution"]="APPROVED"
        self.write()
        self.blocked()

    def test_no_overrides(self):
        self.approved()
        self.blocked(['test:east','test:west'])
        self.blocked(['test:unknown'])

    def test_changed_credit_or_hash(self):
        self.approved()
        self.rows[0]['Credit']='Changed'
        self.write()
        self.blocked()
        self.rows[0]['Credit']='Test fixture'
        self.rows[0]['Source SHA256']='a'*64
        self.write()
        self.blocked()

    def test_changed_archive(self):
        self.approved()
        with (self.lib/'tracks-fixture-east.zip').open('ab') as f:
            f.write(b'changed')
        self.blocked()

    def test_selection_and_no_replace(self):
        self.approved()
        self.runstage()
        entries=sorted(f.name for f in self.dest.iterdir())
        self.assertEqual(entries,['pack-index.zip','tracks-fixture-east.zip'])
        with zipfile.ZipFile(self.dest/'pack-index.zip') as z:
            book=json.loads(z.read('catalog.json'))
        self.assertEqual(book['channel'],'reviewed')
        self.assertEqual([p['entries'][0]['id'] for p in book['packs']],['test:east'])
        with self.assertRaises(ValueError):
            self.runstage()


if __name__=='__main__':
    unittest.main()
