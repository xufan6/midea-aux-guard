// Only the controller selects the release URL. No secrets or upload grants in the browser.
let current, busy=false, expires=0, fileBuild='', fileValid=false, lastNotice=null;
const wait=ms=>new Promise(resolve=>setTimeout(resolve,ms));
const notice=(key,args=[],bad=false)=>{
  lastNotice=key?{key,args,bad}:null;
  el('updateResult').textContent=key?t(key,...args):'';
  el('updateResult').className=bad?'pending':'ok';
};
function rerenderUpdate(){
  if(lastNotice){
    el('updateResult').textContent=t(lastNotice.key,...lastNotice.args);
    el('updateResult').className=lastNotice.bad?'pending':'ok';
  }
  if(current)renderUpdate(current,false);
}
function renderWindow(){
  const seconds=Math.max(0,Math.ceil((expires-performance.now())/1000));
  if(current?.boot_ready==='0'){
    el('window').textContent=t('winWaitBoot');
    el('send').disabled=true;
    return;
  }
  const open=seconds>0;
  el('window').textContent=open?t('winOpen',Math.floor(seconds/60),String(seconds%60).padStart(2,'0')):t('winLocked');
  el('send').disabled=busy||!open||!fileValid||['checking','uploading','installing'].includes(current?.updates);
}
function renderUpdate(s,fromFetch=true){
  if(current && current.chip!==s.chip){
    clearImage();
  }
  current=s;
  if(!s.updates)return;
  el('firmware').hidden=false;
  if(fromFetch)expires=performance.now()+Number(s.upload_s||0)*1000;
  renderWindow();
  const running=s.boot_ready==='0'||['installing','uploading','checking'].includes(s.updates);
  el('check').disabled=busy||running;
  el('install').hidden=s.updates!=='available';
  el('install').disabled=busy;
  el('install').textContent=t('installVer',s.latest);
  el('image').disabled=busy||running;
  if(!busy){
    const relKey='rel_'+s.updates;
    const arg=s.updates==='available'?s.latest:(s.updates==='installing'||s.updates==='uploading'?s.update_pct:undefined);
    el('release').textContent=s.boot_ready==='0'?t('relWaitBoot'):(arg!==undefined?t(relKey,arg):t(relKey));
  }
}
async function updateRequest(action,value){
  const r=await fetch('/firmware/'+action,{method:'POST',headers:{'Content-Type':'application/octet-stream','X-Aux-Guard':'update'},
    body:value,credentials:'omit',cache:'no-store',redirect:'error'});
  if(!r.ok||await r.text()!=='OK')throw new I18nError('updRefused');
}
async function runAction(fn){
  if(busy)return;
  busy=true;renderUpdate(current,false);notice('');el('release').textContent='';
  try{await fn();}catch(e){
    if(e?.i18nKey)notice(e.i18nKey,e.i18nArgs,true);
    else notice('updInterrupted',[],true);
  }
  finally{busy=false;renderUpdate(current,false);refresh();}
}
el('check').onclick=()=>runAction(async()=>{
  notice('updChecking');
  await updateRequest('check',String(Math.floor(Date.now()/1000)));
  for(let i=0;i<40;i++){
    await wait(1000);
    const s=await readStatus();renderUpdate(s);
    if(s.updates!=='checking'){notice('');return;}
  }
  throw new I18nError('updCheckTimeout');
});
async function confirmBoot(before,build,version){
  for(let i=0;i<100;i++){
    await wait(1500);
    let s;
    try{s=await readStatus();}catch{continue;}
    renderUpdate(s);
    if(s.chip!==before.chip)throw new I18nError('updChipMismatch');
    if(s.slot===before.slot){
      if(s.updates==='idle')throw new I18nError('updRollback');
      if(['failed','rejected'].includes(s.updates))throw new I18nError('updPrevRunning');
      if(s.updates==='installing')notice('rel_installing',[s.update_pct]);
      continue;
    }
    if((build&&s.build!==build)||(version&&s.version!==version))
      throw new I18nError('updDiffBuild');
    if(s.devices!==before.devices||s.wifi!==before.wifi||s.pairs!==before.pairs)
      throw new I18nError('updProfileMismatch');
    if(s.boot_ready!=='1'){notice('updValidating',[s.version,s.slot]);continue;}
    notice('updConfirmed',[s.version,s.slot]);
    clearImage();
    return;
  }
  throw new I18nError('updVerifyTimeout');
}
el('install').onclick=()=>{
  const before=current;
  if(before.updates!=='available'||!confirm(t('confirmInstall',before.latest)))return;
  runAction(async()=>{
    notice('updInstallingOfficial');
    await updateRequest('install',before.latest);
    await confirmBoot(before,null,before.latest);
  });
};
function clearImage(){
  el('image').value='';
  el('filename').textContent='';
  fileValid=false;
}
el('image').onchange=async()=>{
  fileValid=false;renderWindow();notice('');
  const file=el('image').files[0];
  if(!file)return;
  el('filename').textContent=file?.name||'';
  const chip=current?.chip;
  const chipId={'ESP32-C3':5,'ESP32-S3':9}[chip];
  if(!chipId){notice('updNeedChip',[],true);return;}
  const bytes=new Uint8Array(await file.slice(0,192).arrayBuffer());
  if(el('image').files[0]!==file)return;
  if(file.size<320||file.size>0x1e0000||file.size%16||bytes[0]!==0xe9||bytes[12]!==chipId||bytes[13]!==0||
     bytes[23]!==1||new DataView(bytes.buffer).getUint32(32,true)!==0xabcd5432){
    notice('updBadFile',[chip],true);return;
  }
  fileBuild=Array.from(bytes.slice(176,184),x=>x.toString(16).padStart(2,'0')).join('');
  fileValid=true;renderWindow();
};
el('send').onclick=()=>{
  const file=el('image').files[0],before=current,build=fileBuild;
  if(!fileValid||!file||expires<=performance.now()||!confirm(t('confirmUpload')))return;
  runAction(async()=>{
    expires=0;renderWindow();notice('updUploading');
    const r=await fetch('/firmware/upload',{method:'PUT',body:file,credentials:'omit',cache:'no-store',redirect:'error',
      headers:{'Content-Type':'application/octet-stream','X-Aux-Guard':'upload'}});
    if(!r.ok||await r.text()!=='OK')throw new I18nError('updUploadFailed');
    notice('updRestarting');
    await confirmBoot(before,build,null);
  });
};
el('manual').ontoggle=()=>{if(el('manual').open)refresh();};
setInterval(()=>{if(el('manual').open&&!document.hidden)renderWindow();},1000);
