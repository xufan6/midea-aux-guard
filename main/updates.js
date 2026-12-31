// Only the controller selects the release URL. No secrets or upload grants in the browser.
let current, busy=false, expires=0, fileBuild='', fileValid=false;
const wait=ms=>new Promise(resolve=>setTimeout(resolve,ms));
const notice=(text,bad=false)=>{
  el('updateResult').textContent=text;
  el('updateResult').className=bad?'pending':'ok';
};
function renderWindow(){
  const seconds=Math.max(0,Math.ceil((expires-performance.now())/1000));
  if(current?.boot_ready==='0'){
    el('window').textContent='Wait for startup confirmation before pressing BOOT.';
    el('send').disabled=true;
    return;
  }
  const open=seconds>0;
  el('window').textContent=open?'One upload open · '+Math.floor(seconds/60)+':'+String(seconds%60).padStart(2,'0')+' left':
    'Locked · Tap and release BOOT to allow one upload for 10 minutes.';
  el('send').disabled=busy||!open||!fileValid||['checking','uploading','installing'].includes(current?.updates);
}
function renderUpdate(s){
  if(current && current.chip!==s.chip){
    fileValid=false;el('image').value='';
  }
  current=s;
  if(!s.updates)return;
  el('firmware').hidden=false;
  expires=performance.now()+Number(s.upload_s||0)*1000;
  renderWindow();
  const running=s.boot_ready==='0'||['installing','uploading','checking'].includes(s.updates);
  el('check').disabled=busy||running;
  el('install').hidden=s.updates!=='available';
  el('install').disabled=busy;
  el('install').textContent='Install v'+s.latest;
  el('image').disabled=busy||running;
  if(!busy){
    const text={idle:'',current:'No newer release found.',available:'Version '+s.latest+' is available.',
      checking:'Checking for updates…',invalid:'Release details do not match this controller.',
      failed:'Update failed. Check the connection and try again.',rejected:'Image rejected. Tap BOOT before retrying.',
      installing:'Installing… '+s.update_pct+'%',uploading:'Receiving… '+s.update_pct+'%'};
    el('release').textContent=s.boot_ready==='0'?'Waiting for startup confirmation…':text[s.updates]||'';
  }
}
async function updateRequest(action,value){
  const r=await fetch('/firmware/'+action,{method:'POST',headers:{'Content-Type':'application/octet-stream','X-Aux-Guard':'update'},
    body:value,credentials:'omit',cache:'no-store',redirect:'error'});
  if(!r.ok||await r.text()!=='OK')throw Error('Request refused. Check for updates again.');
}
async function runAction(fn){
  if(busy)return;
  busy=true;renderUpdate(current);notice('');el('release').textContent='';
  try{await fn();}catch(e){notice(e.message||'Update interrupted. Check controller status.',true);}
  finally{busy=false;renderUpdate(current);refresh();}
}
el('check').onclick=()=>runAction(async()=>{
  notice('Checking for a newer release…');
  await updateRequest('check',String(Math.floor(Date.now()/1000)));
  for(let i=0;i<40;i++){
    await wait(1000);
    const s=await readStatus();renderUpdate(s);
    if(s.updates!=='checking'){notice('');return;}
  }
  throw Error('Check timed out. Try again later.');
});
async function confirmBoot(before,build,version){
  for(let i=0;i<100;i++){
    await wait(1500);
    let s;
    try{s=await readStatus();}catch{continue;}
    renderUpdate(s);
    if(s.chip!==before.chip)throw Error('A different chip responded. Check the controller address.');
    if(s.slot===before.slot){
      if(s.updates==='idle')throw Error('The original partition is running. The update did not start or was rolled back.');
      if(['failed','rejected'].includes(s.updates))throw Error('Update failed. The previous firmware is still running.');
      if(s.updates==='installing')notice('Installing… '+s.update_pct+'%');
      continue;
    }
    if((build&&s.build!==build)||(version&&s.version!==version))
      throw Error('The controller returned a different build. Check the running version.');
    if(s.devices!==before.devices||s.wifi!==before.wifi||s.pairs!==before.pairs)
      throw Error('Firmware changed. Check the saved Wi-Fi and AC profiles.');
    if(s.boot_ready!=='1'){notice('Running v'+s.version+' on '+s.slot+'. Waiting for boot validation…');continue;}
    notice('Confirmed v'+s.version+' on '+s.slot+'. Saved profile counts match.');
    el('image').value='';fileValid=false;
    return;
  }
  throw Error('Could not verify the new partition. Check Status before retrying.');
}
el('install').onclick=()=>{
  const before=current;
  if(before.updates!=='available'||!confirm('Install v'+before.latest+' and restart? Keep power connected.'))return;
  runAction(async()=>{
    notice('Installing official firmware…');
    await updateRequest('install',before.latest);
    await confirmBoot(before,null,before.latest);
  });
};
el('image').onchange=async()=>{
  fileValid=false;renderWindow();notice('');
  const file=el('image').files[0];
  if(!file)return;
  const chip=current?.chip;
  const chipId={'ESP32-C3':5,'ESP32-S3':9}[chip];
  if(!chipId){notice('Refresh Status to identify the controller.',true);return;}
  const bytes=new Uint8Array(await file.slice(0,192).arrayBuffer());
  if(el('image').files[0]!==file)return;
  if(file.size<320||file.size>0x1e0000||file.size%16||bytes[0]!==0xe9||bytes[12]!==chipId||bytes[13]!==0||
     bytes[23]!==1||new DataView(bytes.buffer).getUint32(32,true)!==0xabcd5432){
    notice('Select an '+chip+' OTA application (.ota.bin), not a factory image.',true);return;
  }
  fileBuild=Array.from(bytes.slice(176,184),x=>x.toString(16).padStart(2,'0')).join('');
  fileValid=true;renderWindow();
};
el('send').onclick=()=>{
  const file=el('image').files[0],before=current,build=fileBuild;
  if(!fileValid||!file||expires<=performance.now()||!confirm('Install this file and restart? Only use firmware you trust.'))return;
  runAction(async()=>{
    expires=0;renderWindow();notice('Uploading… Keep power connected.');
    const r=await fetch('/firmware/upload',{method:'PUT',body:file,credentials:'omit',cache:'no-store',redirect:'error',
      headers:{'Content-Type':'application/octet-stream','X-Aux-Guard':'upload'}});
    if(!r.ok||await r.text()!=='OK')throw Error('Upload refused or interrupted. Check the file and tap BOOT to retry.');
    notice('Restarting. Waiting for the controller…');
    await confirmBoot(before,build,null);
  });
};
el('manual').ontoggle=()=>{if(el('manual').open)refresh();};
setInterval(()=>{if(el('manual').open&&!document.hidden)renderWindow();},1000);
