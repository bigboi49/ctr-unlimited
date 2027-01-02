// Exercise the owner script without Drive credentials or external requests.
// A fixture with one layered racer and one course covers all three directories.
// Run with Node.js. The game and Pack Garage do not require Node.
'use strict';
const fs=require('fs'), path=require('path'), vm=require('vm'), assert=require('assert');
const base='https://drive.google.com/drive/folders/snapshot_123';
const code=fs.readFileSync(path.join(__dirname,'MakeDriveLink.gs'),'utf8')
             .replace('PASTE_GOOGLE_DRIVE_FOLDER_LINK_HERE',base+'?usp=sharing');
const index='pack-index.zip', name='pack-garage.zip';
const store={};
function pack(file,quality){
  const id='data_'+quality+'_000';
  store[file]={name:file,id:id,key:'key_'+quality,path:(['','low/','medium/',''][quality])+file,
               size:42,sha:'a'.repeat(64)};
  return {count:1,file,quality,size:42,sha256:store[file].sha};
}
const top=pack('characters-test.zip',3);
top.levels=[pack('characters-test-low.zip',1),pack('characters-test-medium.zip',2)];
const testData={catalog:{format:'ctr-unlimited-browser-v2',packs:[top,pack('tracks-hill.zip',0)]},entries:store,indexSize:1024};

function makeFixture(data,save){
  const root='snapshot_123';
  const lists={[root]:[],level_low:[],level_medium:[]};
  const folder='application/vnd.google-apps.folder';
  for(const level of ['low','medium'])lists[root].push({name:level,id:'level_'+level,mimeType:folder});
  const zip=(item,size=10)=>({id:'zip_'+item,name:item,size:String(size),mimeType:'application/zip',webContentLink:'https://drive.google.com/uc?id=ignored'});
  lists[root].push(zip(index,data.indexSize),zip('other.zip'),zip('characters-unlisted.zip'));
  for(const item of Object.values(data.entries)){
    const level=item.path.includes('/')?'level_'+item.path.split('/')[0]:root;
    lists[level].push({...zip(item.name,item.size),id:item.id,resourceKey:item.key,sha256Checksum:item.sha});
  }
  const owner={id:root,mimeType:folder,permissions:[{type:'anyone',role:'reader',allowFileDiscovery:false}],resourceKey:'0-test'};
  const result={lists,owner,writes:0,reads:0,locks:0,pages:0};
  const source={setName(n){assert.equal(n,index);return this;},setContentType(){return this;}};
  const fileId='pack_manifest_112';
  const put=(props,id,blob)=>{
    assert.equal(props.name,name);
    assert.equal(blob.name,name);
    const table=blob.parts[1];
    assert.equal(table.format,'ctr-funlimited-drive-v1');
    assert.equal(table.folder,root);
    assert.equal(table.files.length,Object.keys(data.entries).length);
    for(const a of table.files) {
      assert.equal(a.id,data.entries[a.file].id);
      assert.equal(a.key,data.entries[a.file].key);
    }
    assert.equal(blob.parts[0],source);
    result.table=table;
    result.writes++;
    if(id)assert.equal(id,fileId);
    else {assert.deepEqual(props.parents,[root]);lists[root].push({...props,id:fileId});}
    return {id:fileId,webViewLink:'https://drive.google.com/file/d/'+fileId+'/view?usp=sharing',webContentLink:'https://drive.google.com/uc?id='+fileId,resourceKey:'0-pack',
            sha256Checksum:save?save(table):'0'.repeat(64)};
  };
  const space={
    console:{log(){}},
    LockService:{getScriptLock(){return {waitLock(){result.locks++;},releaseLock(){result.locks--;}};}},
    DriveApp:{getFileById(id){assert.equal(id,'zip_'+index);result.reads++;return {getBlob(){return source;}};}},
    Drive:{Files:{
      get(id){assert.equal(id,root);return owner;},
      list(o){
        result.pages++;
        const id=/^'([A-Za-z0-9_-]+)' in parents and trashed = false$/.exec(o.q)[1];
        const list=lists[id], start=Number(o.pageToken||0);
        assert(list);assert(o.fields.includes('sha256Checksum'));
        // Deliberately split each folder even for the small fixture.
        const end=start+(start===0?1:250);
        return {files:list.slice(start,end),nextPageToken:end<list.length?String(end):undefined,
                incompleteSearch:result.incomplete};
      },
      create(props,body){return put(props,null,body);},update:put
    }},
    Utilities:{
      unzip(value){assert.equal(value,source);return [{getName(){return 'catalog.json';},getDataAsString(){return JSON.stringify(data.catalog);}}];},
      newBlob(value,mime,n){assert.equal(n,'drive.json');return JSON.parse(value);},
      zip(parts,n){return {parts,name:n};}
    }
  };
  vm.runInNewContext(code,space);
  result.run=()=>space.makeGarageLink();
  return result;
}
function failures(){
  const fixture=makeFixture(testData);
  const fresh=fixture.run();
  assert(fresh.startsWith(base+'?resourcekey=0-test#garage=pack_manifest_112.0-pack.'));
  assert.equal(fixture.run(),fresh);
  assert.equal(fixture.reads,2);
  assert.equal(fixture.writes,2);
  assert.equal(fixture.locks,0);
  for(const [edit,problem] of [
    [f=>f.owner.permissions=[],/Viewer/],
    [f=>f.owner.permissions[0].role='writer',/Viewer/],
    [f=>f.incomplete=true,/Incomplete/],
    [f=>f.lists.level_medium=[],/Missing/],
    [f=>f.lists.level_low.push(f.lists.level_low[0]),/Duplicate/],
    [f=>f.lists.level_low[0].copyRequiresWriterPermission=true,/download access/],
    [f=>f.lists.level_medium[0].sha256Checksum='bad',/incomplete upload/],
    [f=>f.lists.level_medium[0].size='1',/incomplete upload/],
    [f=>f.lists.snapshot_123.push({name}),/unrelated/]
  ]){
    const bad=makeFixture(testData);
    edit(bad);assert.throws(bad.run,problem);assert.equal(bad.writes,0);assert.equal(bad.locks,0);
  }
  console.log('Drive owner checks passed for create, refresh, paging, sharing, malformed uploads and unrelated files.');
}
if(require.main===module)failures();
module.exports=makeFixture;
