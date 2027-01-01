'use strict';
const el=id=>document.getElementById(id);
function message(text,progress=false,field=null){
  const action=!el('auth').hidden?'login':!el('choose').hidden?'save':null;
  if(!action)el('auth').before(el('message'));
  feedback(el('message'),action&&el(action),text,progress,field);
}
const reopen='Hold BOOT for 3 seconds, release and reload this page.';
const encoder = new TextEncoder();
function cleanLabel(value){
  let out='';
  for(const ch of String(value||'').trim().replace(/[\x00-\x1f\x7f]/g,'')){
    if(encoder.encode(out+ch).length>48)break;
    out+=ch;
  }
  return out;
}
function identity(unit){
  const label=document.createElement('span');
  label.className='identity';
  label.textContent=[...new Set([unit.room,unit.name].filter(Boolean))].join(' · ')||unit.model;
  const detail=document.createElement('small');
  detail.textContent=String(unit.id);
  label.append(detail);
  return label;
}
function hex(value, length) {
  if (typeof value !== 'string' || value.length !== length*2 || !/^[0-9a-f]+$/i.test(value)) return null;
  return value.match(/../g).map(byte => parseInt(byte,16));
}
function credentials(profile) {
  if (Number(profile.protocol ?? 3) !== 3) return [];
  const pairs = Object.values(profile.token_candidates || {});
  if (!pairs.length) pairs.push(profile);
  return pairs.map(pair => {
    const token = hex(pair?.token,64), key = hex(pair?.key,32);
    return token && key ? [...token,...key] : null;
  }).filter(Boolean);
}
function encode(items) {
  if (!items.length || items.length>8) throw Error('Select 1 to 8 air conditioners.');
  const devices = [2, items.length];
  for (const unit of items) {
    if (unit.pairs.length>4) throw Error('Each AC can have up to four candidate credential pairs.');
    let id = unit.id;
    for (let i=0; i<8; i++) { devices.push(id%256); id = Math.floor(id/256); }
    devices.push(...encoder.encode(unit.model),unit.pairs.length);
    for (const pair of unit.pairs) devices.push(...pair);
    for(const text of [unit.name,unit.room]){
      const bytes=encoder.encode(text);
      devices.push(bytes.length,...bytes);
    }
  }
  return new Uint8Array(devices);
}
const stamp=()=>new Date().toISOString().replace(/\D/g,'').slice(0,14);
const nonce=()=>Array.from(crypto.getRandomValues(new Uint8Array(16)), b=>b.toString(16).padStart(2,'0')).join('');
const sha=x=>CryptoJS.SHA256(x).toString();
const md5=x=>CryptoJS.MD5(x).toString();
function udpId(id,little) {
  let bytes=BigInt(id).toString(16).padStart(12,'0').match(/../g);
  if (little) bytes.reverse();
  let h=sha(CryptoJS.enc.Hex.parse(bytes.join(''))).match(/../g).map(x=>parseInt(x,16));
  return h.slice(0,16).map((x,i)=>(x^h[i+16]).toString(16).padStart(2,'0')).join('');
}
function loginFields(identifier,source) {
  if (!/^[\x00-\x7f]+$/.test(source)) throw Error('UNSUPPORTED');
  return {password:sha(identifier+sha(source)+provider.login_key),iampwd:md5(md5(source))};
}
let session='',choices=[],batch=null,checking=null,busy=false;
const fail=text=>{throw new Error(text);};
async function post(path,body,additional={}){
  let response,data;
  try{
    response=await fetch(path,{method:'POST',body,credentials:'omit',redirect:'error',
      headers:{'X-Setup':'lan','Content-Type':'application/octet-stream',...additional},referrerPolicy:'no-referrer',cache:'no-store'});
    data=await response.text();
  }catch{
    if(path==='/commit')fail('The board did not confirm the save. Check controller status after it reconnects.');
    fail('Lost contact with the controller. Rejoin your home Wi-Fi and try again.');
  }
  if(response.status===403)fail('Setup expired. '+reopen);
  if(response.status===409)fail('Another setup request is running. Try again shortly.');
  if(!response.ok&&path.startsWith('/cloud/'))fail('Could not reach Meiju. Check that your home Wi-Fi has internet access and try again.');
  if(!response.ok)fail('Controller request failed. Check the board and home Wi-Fi.');
  return data.trim();
}
async function api(path,fields){
  const now=Math.floor(Date.now()/1000).toString();
  const json=JSON.stringify({...fields,reqId:nonce(),stamp:fields.stamp||stamp()});
  const sign=CryptoJS.HmacSHA256(provider.iot_key+json+now,provider.hmac_key).toString();
  const headers={'Content-Type':'application/json; charset=utf-8',secretVersion:'1',random:now,sign};
  if(session)headers.accessToken=session;
  const data=await post('/cloud/'+path,json,headers);
  let response;
  try{response=JSON.parse(data);}catch{fail('Meiju returned an unreadable response.');}
  if(Number(response.code)!==0||!response.data){
    const code=Number(response.code);
    const detail=Number.isInteger(code)?' (code '+code+')':'';
    if(path==='identify'||path==='login')
      fail('Sign-in failed'+detail+'. Check your phone number and Meiju password.');
    fail('Could not load AC details from Meiju'+detail+'. Try again.');
  }
  return response.data;
}
const selection=()=>choices.filter(unit=>unit.box.checked);
const covers=units=>batch&&units.every(unit=>batch.units.includes(unit));

function result(unit,text,style=''){
  unit.result.textContent=text;
  unit.result.className='check '+style;
}
function updateCount(){
  const units=selection(),n=units.length;
  el('chosen-count').textContent=n>8?'Choose up to 8 ACs. '+n+' selected.':n+' of '+choices.length+' selected';
  el('save').textContent='Save '+n+(n===1?' AC':' ACs')+' and restart';
  el('save').disabled=busy||n<1||n>8;
  el('missing-note').hidden=!units.some(unit=>!unit.pairs.length);
  el('offline-note').hidden=!units.some(unit=>unit.noReply);
}
function changed(){
  if(busy)return;
  message('');
  updateCount();
  const units=selection();
  if(checking||!units.length||units.length>8||covers(units))return;
  check(units).then(()=>{
    // A selection made during the first check may include another AC
    // when the account has more than eight devices.
    if(!busy&&!covers(selection()))changed();
  }).catch(error=>{if(!busy)message(error.message);});
}
el('choices').onchange=changed;
function list(records) {
  const known=new Set();
  el('choices').replaceChildren();
  choices=[];
  for(const item of records) {
    const id=Number(item.device_id);
    if(Number(item.type??172)!==172||!Number.isSafeInteger(id)||id<=0||id>0xffffffffffff||known.has(id))continue;
    known.add(id);
    const model=/^[a-z0-9]{8}$/i.test(item.model)?item.model:'00000000';
    const name=cleanLabel(item.name),room=cleanLabel(item.room);
    const box=document.createElement('input');
    box.type='checkbox';box.checked=true;
    const label=document.createElement('label');
    label.className='ac';
    const unit={id,name,room,model,box,pairs:credentials(item),result:document.createElement('span')};
    result(unit,unit.pairs.length?'Not checked':'Missing credentials','pending');
    label.append(box,identity(unit),unit.result);
    el('choices').append(label);
    choices.push(unit);
  }
  if(!choices.length)fail('No ACs found. Sign in with the Meiju account linked to your ACs.');
  el('choose').hidden=false;el('auth').hidden=true;
  el('step').textContent='MIDEA AUX GUARD · 3 / 3';
  el('title').textContent='Choose air conditioners';
  resetScroll();changed();
}
async function signIn(){
  let account=el('account').value.trim(),password=el('pw').value,proof=null;
  document.activeElement?.blur();
  if(!account)return message('Enter your Meiju account.',false,el('account'));
  if(!password)return message('Enter your Meiju password.',false,el('pw'));
  if(!/^[\x00-\x7f]+$/.test(account+password))return message('This provider supports ASCII credentials only.');
  el('cancel').disabled=el('fields').disabled=true;
  el('pw').value='';
  try{
    const deviceId=sha('Hello, '+account+'!').slice(0,16);
    const base=()=>({src:provider.app_id,format:'2',platformId:'1',deviceId,uid:null,clientType:'1',appId:provider.app_id,language:'en_US'});
    message('Contacting Meiju…',true);
    const info=await api('identify',{...base(),loginAccount:account});
    if(!info.loginId)fail('Could not start sign-in.');
    proof=loginFields(String(info.loginId),password);
    password='';
    const ts=stamp();
    session=(await api('login',{iotData:{clientType:1,deviceId,...proof,iotAppId:provider.app_id,loginAccount:account,
      reqId:nonce(),stamp:ts},data:{appKey:provider.app_key,deviceId,platform:2},timestamp:ts,stamp:ts})).mdata?.accessToken;
    proof=null;
    if(!session)fail('Meiju did not return a session.');
    el('account').value='';account='';
    el('auth').hidden=true;
    el('title').textContent='Loading air conditioners';
    resetScroll();
    await loadACs(base());
  }catch(error){message(error.message);}
  finally{account='';password='';proof=null;el('cancel').disabled=el('fields').disabled=false;}
}
let retryTimeout;
function signInAgain(){
  clearTimeout(retryTimeout);
  session='';
  el('retryList').onclick=null;
  el('listError').hidden=true;
  el('auth').hidden=false;
  el('title').textContent='Sign in to Meiju';
  message('');resetScroll();
}
el('again').onclick=signInAgain;
async function loadACs(base){
  clearTimeout(retryTimeout);
  el('retryList').onclick=null;
  el('listError').hidden=el('cancel').disabled=true;
  message('Signed in. Reading your ACs…',true);
  try{
    const homes=(await api('appliances',{homegroupId:null})).homeList||[];
    const ids=new Set(),rows=new Map();
    for(const h of homes) {
      if(h.homegroupId!=null)ids.add(String(h.homegroupId));
      for(const room of h.roomList||[])for(const unit of room.applianceList||[]) {
        const id=String(unit.applianceCode);
        if(parseInt(unit.type,16)!==172||!/^\d{1,15}$/.test(id)||Number(id)>0xffffffffffff||rows.has(id))continue;
        rows.set(id,{device_id:id,model:unit.sn8,name:unit.name||unit.applianceName,room:room.roomName||room.name||unit.roomName,token_candidates:{},home:h.homegroupId});
      }
    }
    if(rows.size){
      try{for(const h of (await api('homes',{})).homeList||[])ids.add(String(h.homegroupId));}catch{}
    }
    let count=0;
    for(const [id,row] of rows){
      message('Retrieving AC credentials… '+(++count)+' / '+rows.size,true);
      const groupIds=new Set(row.home!=null?[String(row.home),...ids]:ids);
      for(const homegroupId of groupIds) {
        for(const method of [1,2]){
          const udpid=udpId(id,method===2);
          try{
            const data=await api('pairs',{...base,udpid,homegroupId,applianceCodes:[id]});
            const found=data.tokenlist?.find(v=>v.udpId===udpid);
            if(found&&hex(found.token,64)&&hex(found.key,32))row.token_candidates[method]={token:found.token,key:found.key};
          }catch{/* Keep every AC, including ones without credentials. */}
        }
        if(Object.keys(row.token_candidates).length)break;
      }
    }
    list([...rows.values()]);
    session='';
  }catch(error){
    message(error.message);
    el('listError').hidden=false;
    el('retryList').onclick=()=>loadACs(base);
    retryTimeout=setTimeout(()=>{
      signInAgain();
      message('Sign in again to reload your ACs.');
    },60000);
  }finally{el('cancel').disabled=false;}
}
el('login').onclick=signIn;
el('pw').onkeydown=e=>{if(e.key==='Enter'&&!e.isComposing&&!el('fields').disabled)signIn();};
for(const id of ['account','pw'])el(id).oninput=()=>message('');
// One in-flight check and one board ticket. Bits always index the original
// check order, never the shorter list after the user changes a checkbox.
function check(units){
  batch=null;
  for(const unit of choices){
    unit.noReply=false;
    if(unit.pairs.length)result(unit,units.includes(unit)?'Checking…':'Not checked');
  }
  updateCount();
  checking=verify(units).finally(()=>{checking=null;});
  return checking;
}
async function verify(units){
  let payload;
  try{
    payload=encode(units);
    const data=await post('/verify',payload);
    if(data==='EXPIRED')fail('Setup expired. '+reopen);
    const match=/^OK (\d+) ([a-f0-9]{32}) (\d+)$/.exec(data);
    if(!match||Number(match[1])>=(1<<units.length)||Number(match[3])<1||Number(match[3])>120)
      fail('Could not verify this list. Try saving again.');
    const mask=Number(match[1]);
    units.forEach((unit,i)=>{
      if(!unit.pairs.length)return;
      unit.noReply=!(mask&(1<<i));
      result(unit,unit.noReply?'No LAN reply':'Status verified',unit.noReply?'pending':'ok');
    });
    batch={units,ticket:match[2],expires:Date.now()+Number(match[3])*1000};
    updateCount();
  }catch(error){
    for(const unit of units)if(unit.pairs.length)result(unit,'Not checked','pending');
    throw error;
  }finally{payload?.fill(0);}
}
async function commit(units){
  if(checking)await checking;
  for(let attempt=0;attempt<2;attempt++){
    if(!covers(units)||Date.now()>=batch.expires)await check(units);
    const bits=batch.units.reduce((bits,unit,i)=>units.includes(unit)?bits|(1<<i):bits,0);
    const body=new Uint8Array([...encoder.encode(batch.ticket),bits]);
    const reply=await post('/commit',body);
    if(reply!=='EXPIRED')return reply;
    // Only an explicit rejection allows retry. Never repeat an uncertain write.
    batch=null;
  }
  fail('Selection expired. Check your choices and save again.');
}
async function checkRestart(expected){
  const savedAt=Date.now();
  for(let i=0;i<30;i++){
    await new Promise(resolve=>setTimeout(resolve,1800));
    const controller=new AbortController();
    const timer=setTimeout(()=>controller.abort(),1500);
    try{
      const r=await fetch('/status',{cache:'no-store',credentials:'omit',redirect:'error',signal:controller.signal});
      if(!r.ok)continue;
      const state=Object.fromEntries((await r.text()).trim().split(/\s+/).map(field=>field.split('=')));
      // A delayed reboot can still serve old profiles with the same IDs.
      if(!(Number(state.uptime_s)<=(Date.now()-savedAt)/1000+1))continue;
      if(state.setup_step!=='0'||!(Number(state.wifi)>0)||!(Number(state.devices)>=expected.length))continue;
      const saved=Array.from({length:Number(state.devices)},(_,i)=>state['ac'+(i+1)]?.split(',')[1]);
      // Each status row can match only one AC, even when ID suffixes coincide.
      if(!expected.every(id=>{
        const index=saved.indexOf(id);
        if(index<0)return false;
        saved.splice(index,1);
        return true;
      }))continue;
      location.replace('/');
      return;
    }catch{/* The board restarts and obtains a new DHCP lease. */}
    finally{clearTimeout(timer);}
  }
  el('result').textContent='The controller confirmed the save. It has not reconnected at this address yet.';
  el('reconnect').textContent='Check home Wi-Fi. If the address changed, try midea-aux-guard.local or check your router.';
  el('dashboard').href='http://midea-aux-guard.local/';
  el('dashboard').hidden=false;
}
async function finish(save){
  if(busy||el('cancel').disabled)return;
  const units=selection();
  if(save&&(!units.length||units.length>8))return;
  const expected=units.map(unit=>String(unit.id).slice(-4).padStart(4,'0'));
  busy=true;
  clearTimeout(retryTimeout);
  el('cancel').disabled=el('pick').disabled=el('fields').disabled=true;
  el('retryList').disabled=el('again').disabled=true;
  message(save?'Saving to the controller…':'Cancelling setup…',true);
  try{
    if(!save&&checking)await checking.catch(()=>{});
    const reply=save?await commit(units):await post('/cancel','cancel');
    if(reply==='FULL')fail('The board holds eight ACs in total. Select fewer new ACs and try again.');
    if(reply==='STORAGE')fail('Could not verify the settings in flash. Check controller status before retrying.');
    if(reply!=='OK')fail('The controller did not confirm the request. Check its status and try again.');
    el('retryList').onclick=null;
    el('listError').hidden=el('choose').hidden=el('auth').hidden=el('cancel').hidden=true;
    el('title').textContent=save?'Settings saved':'Setup cancelled';
    el('step').textContent='MIDEA AUX GUARD';
    message('');el('done').hidden=false;resetScroll();
    el('result').textContent=save?'Restarting the controller…':'AC selection discarded. Wi-Fi and existing ACs are unchanged.';
    el('reconnect').textContent=save?'Status will open automatically when the controller reconnects.':reopen;
    el('account').value=el('pw').value='';
    el('choices').replaceChildren();
    batch=null;session='';choices=[];
    if(save)checkRestart(expected);else el('dashboard').hidden=false;
  }catch(e){
    busy=false;
    el('cancel').disabled=el('pick').disabled=el('fields').disabled=false;
    el('retryList').disabled=el('again').disabled=false;
    updateCount();message(e.message);
  }
}
el('save').onclick=()=>finish(true);
el('cancel').onclick=()=>finish(false);
addEventListener('pagehide',()=>{clearTimeout(retryTimeout);el('pw').value='';el('account').value='';batch=null;session='';choices=[];});
(async()=>{
  try{
    if(await post('/session','start')!=='OK')fail('Setup unavailable. '+reopen);
    el('auth').hidden=el('cancel').hidden=false;message('');
  }catch(e){message(e.message);}
})();
