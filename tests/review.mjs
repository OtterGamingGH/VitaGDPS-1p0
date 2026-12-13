import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
const [, ,repo,submission]=process.argv;
const cwd=fs.mkdtempSync(path.join(os.tmpdir(),'gd1-'));
try {
  for (const f of ['levels','publish.mjs']) fs.cpSync(path.join(repo,f),path.join(cwd,f),{recursive:true});
  const body=fs.readFileSync(submission,'utf8');
  function run(id,text,automatic=false) {
    const event={repository:{full_name:'OtterGamingGH/VitaGDPS-1p0-LEVELDATA'},action:'created',
      comment:{user:{id},body:'/publish',author_association:'OWNER'},
      issue:{number:999999,user:{login:'Tester',id},body:text}};
    if (automatic) {
      event.action='opened';
      delete event.comment;
      event.issue.author_association='OWNER';
    }
    fs.writeFileSync(path.join(cwd,'event.json'),JSON.stringify(event));
    return spawnSync(process.execPath,['publish.mjs'],{cwd,env:{GITHUB_EVENT_PATH:'event.json'}}).status;
  }
  const catalog=()=>fs.readFileSync(path.join(cwd,'levels/catalog.txt'),'utf8');
  const before=catalog();
  assert.equal(run(123,body),1);
  assert.equal(run(315025075,'invalid'),1);
  assert.equal(run(123,body,true),1);
  assert.equal(run(315025075,'invalid',true),1);
  assert.equal(catalog(),before);
  assert.equal(run(315025075,body,true),0);
  const after=catalog();
  assert.ok(after.startsWith(fs.readFileSync(path.join(cwd,'level-id.txt'),'utf8')+'|'));
  assert.ok(after.includes('|Tester|'));
  assert.equal(run(315025075,body),0);
  assert.equal(catalog(),after);
  console.log('PASS review permissions, invalid submission, publication and duplicate handling');
} finally { fs.rmSync(cwd,{recursive:true}); }
