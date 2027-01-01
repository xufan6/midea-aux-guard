'use strict';
const I18N={
  en:{
    signInTitle:'Sign in to Meiju',
    loadingTitle:'Loading air conditioners',
    chooseTitle:'Choose air conditioners',
    savedTitle:'Settings saved',
    cancelledTitle:'Setup cancelled',
    saveCount:n=>'Save '+n+(n===1?' AC':' ACs')+' and restart',
    checkingController:'Checking the controller…',
    reopen:'Hold BOOT for 3 seconds, release and reload this page.',
    errSelectRange:'Select 1 to 8 air conditioners.',
    errMaxPairs:'Each AC can have up to four candidate credential pairs.',
    errCommitLost:'The board did not confirm the save. Check controller status after it reconnects.',
    errContactLost:'Lost contact with the controller. Rejoin your home Wi-Fi and try again.',
    errExpired:'Setup expired. Hold BOOT for 3 seconds, release and reload this page.',
    errBusy:'Another setup request is running. Try again shortly.',
    errCloud:'Could not reach Meiju. Check that your home Wi-Fi has internet access and try again.',
    errController:'Controller request failed. Check the board and home Wi-Fi.',
    errUnreadable:'Meiju returned an unreadable response.',
    errSignIn:code=>'Sign-in failed'+(Number.isInteger(code)?' (code '+code+')':'')+'. Check your phone number and Meiju password.',
    errLoadDetails:code=>'Could not load AC details from Meiju'+(Number.isInteger(code)?' (code '+code+')':'')+'. Try again.',
    chosenTooMany:n=>'Choose up to 8 ACs. '+n+' selected.',
    chosenCount:(n,total)=>n+' of '+total+' selected',
    stNotChecked:'Not checked',
    stMissingCreds:'Missing credentials',
    stChecking:'Checking…',
    stNoReply:'No LAN reply',
    stVerified:'Status verified',
    errNoAcs:'No ACs found. Sign in with the Meiju account linked to your ACs.',
    enterAccount:'Enter your Meiju account.',
    enterPassword:'Enter your Meiju password.',
    asciiOnly:'This provider supports ASCII credentials only.',
    contactingMeiju:'Contacting Meiju…',
    errStartSignIn:'Could not start sign-in.',
    errNoSession:'Meiju did not return a session.',
    readingAcs:'Signed in. Reading your ACs…',
    retrievingCreds:(count,total)=>'Retrieving AC credentials… '+count+' / '+total,
    signInAgainReload:'Sign in again to reload your ACs.',
    errVerifyList:'Could not verify this list. Try saving again.',
    errSelectionExpired:'Selection expired. Check your choices and save again.',
    saveConfirmedNoReconnect:'The controller confirmed the save. It has not reconnected at this address yet.',
    checkHomeWifi:'Check home Wi-Fi. If the address changed, try midea-aux-guard.local or check your router.',
    saving:'Saving to the controller…',
    cancelling:'Cancelling setup…',
    errFull:'The board holds eight ACs in total. Select fewer new ACs and try again.',
    errStorage:'Could not verify the settings in flash. Check controller status before retrying.',
    errUnconfirmed:'The controller did not confirm the request. Check its status and try again.',
    restarting:'Restarting the controller…',
    discarded:'AC selection discarded. Wi-Fi and existing ACs are unchanged.',
    autoOpenStatus:'Status will open automatically when the controller reconnects.',
    errUnavailable:'Setup unavailable. Hold BOOT for 3 seconds, release and reload this page.'
  },
  zh:{
    signInTitle:'登录美的美居',
    loadingTitle:'正在加载空调列表',
    chooseTitle:'选择空调',
    savedTitle:'配置已保存',
    cancelledTitle:'已取消配置',
    saveCount:n=>'保存 '+n+' 台空调并重启',
    checkingController:'正在检查控制器…',
    reopen:'按住 BOOT 键 3 秒后松开，再刷新此页面。',
    errSelectRange:'请选择 1 到 8 台空调。',
    errMaxPairs:'每台空调最多支持 4 组候选凭据。',
    errCommitLost:'控制器未确认保存结果，请在其重新连接后查看控制器状态。',
    errContactLost:'与控制器失去连接，请重新连接家庭 Wi-Fi 后重试。',
    errExpired:'配置已过期。按住 BOOT 键 3 秒后松开，再刷新此页面。',
    errBusy:'另一个配置请求正在进行中，请稍后再试。',
    errCloud:'无法连接美的美居，请确认家庭 Wi-Fi 可正常上网后重试。',
    errController:'控制器请求失败，请检查控制器和家庭 Wi-Fi。',
    errUnreadable:'美的美居返回了无法解析的响应。',
    errSignIn:code=>'登录失败'+(Number.isInteger(code)?'（错误码 '+code+'）':'')+'。请检查手机号和美居登录密码。',
    errLoadDetails:code=>'无法从美的美居加载空调信息'+(Number.isInteger(code)?'（错误码 '+code+'）':'')+'，请重试。',
    chosenTooMany:n=>'最多选择 8 台空调，当前已选 '+n+' 台。',
    chosenCount:(n,total)=>'已选择 '+n+' / '+total+' 台',
    stNotChecked:'未检测',
    stMissingCreds:'缺少凭据',
    stChecking:'检测中…',
    stNoReply:'局域网无响应',
    stVerified:'状态已验证',
    errNoAcs:'未找到空调，请使用绑定了空调的美居账号登录。',
    enterAccount:'请输入美居账号。',
    enterPassword:'请输入美居登录密码。',
    asciiOnly:'账号和密码只能包含英文字母、数字和半角符号。',
    contactingMeiju:'正在连接美的美居…',
    errStartSignIn:'无法启动登录流程。',
    errNoSession:'美的美居未返回登录会话。',
    readingAcs:'登录成功，正在读取空调列表…',
    retrievingCreds:(count,total)=>'正在获取空调凭据… '+count+' / '+total,
    signInAgainReload:'请重新登录以获取空调列表。',
    errVerifyList:'无法验证此列表，请重新尝试保存。',
    errSelectionExpired:'选择已过期，请核对所选空调后重新保存。',
    saveConfirmedNoReconnect:'控制器已确认保存，但暂未在此地址恢复连接。',
    checkHomeWifi:'请检查家庭 Wi-Fi。如果地址已变更，请尝试访问 midea-aux-guard.local 或查看路由器设备列表。',
    saving:'正在保存到控制器…',
    cancelling:'正在取消配置…',
    errFull:'最多可保存 8 台空调，请少选几台新空调后重试。',
    errStorage:'无法验证闪存中的配置，请先检查控制器状态再重试。',
    errUnconfirmed:'控制器未确认该请求，请检查状态后重试。',
    restarting:'正在重启控制器…',
    discarded:'已放弃本次空调选择，Wi-Fi 和原有空调配置保持不变。',
    autoOpenStatus:'控制器重新连接后将自动打开状态页。',
    errUnavailable:'当前无法进行配置。按住 BOOT 键 3 秒后松开，再刷新此页面。'
  }
};
const el=id=>document.getElementById(id);
let titleKey='signInTitle',msgState={key:'checkingController',args:[]},doneResultKey='',doneReconnectKey='';
let session='',choices=[],batch=null,checking=null,busy=false;
function rerender(){
  el('title').textContent=t(titleKey);
  el('message').textContent=msgState?t(msgState.key,...msgState.args):'';
  for(const unit of choices){
    if(unit.statusKey)unit.result.textContent=t(unit.statusKey);
  }
  if(!el('choose').hidden)updateCount();
  if(doneResultKey)el('result').textContent=t(doneResultKey);
  if(doneReconnectKey)el('reconnect').textContent=t(doneReconnectKey);
}
const i18n=createI18n(I18N,rerender);
const t=i18n.t;
function setTitle(key){titleKey=key;el('title').textContent=t(key);}
function setDone(resultKey,reconnectKey){
  doneResultKey=resultKey;
  doneReconnectKey=reconnectKey;
  el('result').textContent=resultKey?t(resultKey):'';
  el('reconnect').textContent=reconnectKey?t(reconnectKey):'';
}
function message(key,args=[],progress=false,field=null){
  msgState=key?{key,args}:null;
  const text=key?t(key,...args):'';
  const action=!el('auth').hidden?'login':!el('choose').hidden?'save':null;
  if(!action)el('auth').before(el('message'));
  feedback(el('message'),action&&el(action),text,progress,field);
}
function showError(error){
  if(error?.i18nKey)message(error.i18nKey,error.i18nArgs);
  else message('errController');
}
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
function fail(key,...args){
  throw new I18nError(key,...args);
}
function encode(items) {
  if (!items.length || items.length>8) fail('errSelectRange');
  const devices = [2, items.length];
  for (const unit of items) {
    if (unit.pairs.length>4) fail('errMaxPairs');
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
  if (!/^[\x00-\x7f]+$/.test(source)) fail('asciiOnly');
  return {password:sha(identifier+sha(source)+provider.login_key),iampwd:md5(md5(source))};
}
async function post(path,body,additional={}){
  let response,data;
  try{
    response=await fetch(path,{method:'POST',body,credentials:'omit',redirect:'error',
      headers:{'X-Setup':'lan','Content-Type':'application/octet-stream',...additional},referrerPolicy:'no-referrer',cache:'no-store'});
    data=await response.text();
  }catch{
    if(path==='/commit')fail('errCommitLost');
    fail('errContactLost');
  }
  if(response.status===403)fail('errExpired');
  if(response.status===409)fail('errBusy');
  if(!response.ok&&path.startsWith('/cloud/'))fail('errCloud');
  if(!response.ok)fail('errController');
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
  try{response=JSON.parse(data);}catch{fail('errUnreadable');}
  if(Number(response.code)!==0||!response.data){
    const code=Number(response.code);
    if(path==='identify'||path==='login')fail('errSignIn',code);
    fail('errLoadDetails',code);
  }
  return response.data;
}
const selection=()=>choices.filter(unit=>unit.box.checked);
const covers=units=>batch&&units.every(unit=>batch.units.includes(unit));

function result(unit,key,style=''){
  unit.statusKey=key;
  unit.result.textContent=t(key);
  unit.result.className='check '+style;
}
function updateCount(){
  const units=selection(),n=units.length;
  el('chosen-count').textContent=n>8?t('chosenTooMany',n):t('chosenCount',n,choices.length);
  el('save').textContent=t('saveCount',n);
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
  }).catch(error=>{if(!busy)showError(error);});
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
    const unit={id,name,room,model,box,pairs:credentials(item),result:document.createElement('span'),statusKey:''};
    result(unit,unit.pairs.length?'stNotChecked':'stMissingCreds','pending');
    label.append(box,identity(unit),unit.result);
    el('choices').append(label);
    choices.push(unit);
  }
  if(!choices.length)fail('errNoAcs');
  el('choose').hidden=false;el('auth').hidden=true;
  el('step').textContent='MIDEA AUX GUARD · 3 / 3';
  setTitle('chooseTitle');
  resetScroll();changed();
}
async function signIn(){
  let account=el('account').value.trim(),password=el('pw').value,proof=null;
  document.activeElement?.blur();
  if(!account)return message('enterAccount',[],false,el('account'));
  if(!password)return message('enterPassword',[],false,el('pw'));
  if(!/^[\x00-\x7f]+$/.test(account+password))return message('asciiOnly');
  el('cancel').disabled=el('fields').disabled=true;
  el('pw').value='';
  try{
    const deviceId=sha('Hello, '+account+'!').slice(0,16);
    const base=()=>({src:provider.app_id,format:'2',platformId:'1',deviceId,uid:null,clientType:'1',appId:provider.app_id,language:'en_US'});
    message('contactingMeiju',[],true);
    const info=await api('identify',{...base(),loginAccount:account});
    if(!info.loginId)fail('errStartSignIn');
    proof=loginFields(String(info.loginId),password);
    password='';
    const ts=stamp();
    session=(await api('login',{iotData:{clientType:1,deviceId,...proof,iotAppId:provider.app_id,loginAccount:account,
      reqId:nonce(),stamp:ts},data:{appKey:provider.app_key,deviceId,platform:2},timestamp:ts,stamp:ts})).mdata?.accessToken;
    proof=null;
    if(!session)fail('errNoSession');
    el('account').value='';account='';
    el('auth').hidden=true;
    setTitle('loadingTitle');
    resetScroll();
    await loadACs(base());
  }catch(error){showError(error);}
  finally{account='';password='';proof=null;el('cancel').disabled=el('fields').disabled=false;}
}
let retryTimeout;
function signInAgain(){
  clearTimeout(retryTimeout);
  session='';
  el('retryList').onclick=null;
  el('listError').hidden=true;
  el('auth').hidden=false;
  setTitle('signInTitle');
  message('');resetScroll();
}
el('again').onclick=signInAgain;
async function loadACs(base){
  clearTimeout(retryTimeout);
  el('retryList').onclick=null;
  el('listError').hidden=el('cancel').disabled=true;
  message('readingAcs',[],true);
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
      message('retrievingCreds',[++count,rows.size],true);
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
    showError(error);
    el('listError').hidden=false;
    el('retryList').onclick=()=>loadACs(base);
    retryTimeout=setTimeout(()=>{
      signInAgain();
      message('signInAgainReload');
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
    if(unit.pairs.length)result(unit,units.includes(unit)?'stChecking':'stNotChecked');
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
    if(data==='EXPIRED')fail('errExpired');
    const match=/^OK (\d+) ([a-f0-9]{32}) (\d+)$/.exec(data);
    if(!match||Number(match[1])>=(1<<units.length)||Number(match[3])<1||Number(match[3])>120)
      fail('errVerifyList');
    const mask=Number(match[1]);
    units.forEach((unit,i)=>{
      if(!unit.pairs.length)return;
      unit.noReply=!(mask&(1<<i));
      result(unit,unit.noReply?'stNoReply':'stVerified',unit.noReply?'pending':'ok');
    });
    batch={units,ticket:match[2],expires:Date.now()+Number(match[3])*1000};
    updateCount();
  }catch(error){
    for(const unit of units)if(unit.pairs.length)result(unit,'stNotChecked','pending');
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
  fail('errSelectionExpired');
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
  setDone('saveConfirmedNoReconnect','checkHomeWifi');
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
  message(save?'saving':'cancelling',[],true);
  try{
    if(!save&&checking)await checking.catch(()=>{});
    const reply=save?await commit(units):await post('/cancel','cancel');
    if(reply==='FULL')fail('errFull');
    if(reply==='STORAGE')fail('errStorage');
    if(reply!=='OK')fail('errUnconfirmed');
    el('retryList').onclick=null;
    el('listError').hidden=el('choose').hidden=el('auth').hidden=el('cancel').hidden=true;
    setTitle(save?'savedTitle':'cancelledTitle');
    el('step').textContent='MIDEA AUX GUARD';
    message('');el('done').hidden=false;resetScroll();
    setDone(save?'restarting':'discarded',save?'autoOpenStatus':'reopen');
    el('account').value=el('pw').value='';
    el('choices').replaceChildren();
    batch=null;session='';choices=[];
    if(save)checkRestart(expected);else el('dashboard').hidden=false;
  }catch(e){
    busy=false;
    el('cancel').disabled=el('pick').disabled=el('fields').disabled=false;
    el('retryList').disabled=el('again').disabled=false;
    updateCount();showError(e);
  }
}
el('save').onclick=()=>finish(true);
el('cancel').onclick=()=>finish(false);
addEventListener('pagehide',()=>{clearTimeout(retryTimeout);el('pw').value='';el('account').value='';batch=null;session='';choices=[];});
i18n.apply();
(async()=>{
  try{
    if(await post('/session','start')!=='OK')fail('errUnavailable');
    el('auth').hidden=el('cancel').hidden=false;message('');
  }catch(e){showError(e);}
})();
