// Optional offline browser test. Run tools/prepare_web.py first.
// All requests are intercepted. Never use a real account, clipboard or Wi-Fi.
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {gunzipSync} = require('node:zlib');
function source(file) {
    const html = path.join(__dirname, '..', 'main', file);
    const body = gunzipSync(fs.readFileSync(html + '.gz'));
    assert(body.equals(fs.readFileSync(html)), file + ' gzip mismatch');
    return body.toString('utf8');
}
const ap = 'http://192.168.4.1';
const lan = 'http://192.168.10.50';
const policy = "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; " +
    "frame-ancestors 'none'; form-action 'none'; base-uri 'none'; connect-src 'self'";

async function join(browser) {
    const page = await browser.newPage({locale:'en-US',viewport:{width:320,height:760}});
    page.setDefaultTimeout(8000);
    let rescanned=false, attempts=0, state='idle', closed=0, switches=0;
    const setupLink='http://192.168.10.50/setup';
    await page.addInitScript(()=>{
        Object.defineProperty(navigator,'clipboard',{value:undefined});
        document.execCommand=cmd=>{
            if(cmd!=='copy')throw Error('Unexpected clipboard command');
            window.copied=String(getSelection());
            return !window.blockCopy;
        };
    });
    await page.route('**/*', async route=>{
        const req=route.request(), url=req.url();
        if (url===ap+'/') return route.fulfill({body:source('join.html'),contentType:'text/html',
            headers:{'Content-Security-Policy':policy}});
        if (url===ap+'/handoff'){
            if (switches>0){switches--;return route.abort();}
            return route.fulfill({body:state});
        }
        if (url===setupLink) return route.fulfill({body:'Meiju'});
        if (url===ap+'/networks') return route.fulfill({headers:{'X-Storage':'plain'},body:rescanned?'-50 0 41\n-40 0 42':'-60 0 42\n-45 0 41'});
        assert.equal(req.method(),'POST');
        assert.equal(req.headers()['x-setup'],'wifi');
        assert.equal(req.headers()['content-type'],'application/octet-stream');
        if (url===ap+'/rescan') rescanned=true;
        else if(url===ap+'/finish'){
            assert.equal(req.postData(),'192.168.10.50');
            closed++;
        }
        else {
            assert.equal(url,ap+'/join');
            assert.deepEqual(req.postDataBuffer(),Buffer.from([1,66,...Buffer.from('testonly')]));
            attempts++;
            state='checking';
            return route.fulfill({status:202,body:'CHECKING'});
        }
        return route.fulfill({body:'OK'});
    });
    await page.goto(ap+'/');
    const selected=()=>page.locator('#networks option:checked').getAttribute('data-ssid');
    await page.getByText('Strongest selected.',{exact:false}).waitFor();
    assert.equal(await selected(),'A');
    assert(await page.isHidden('#next'));
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
    await page.click('#scan');
    await page.locator('#scan:enabled').waitFor();
    assert.equal(await selected(),'B');
    await page.fill('#pass','short');
    await page.click('#join');
    await page.getByText('Check your Wi-Fi password.').waitFor();
    assert.equal(attempts,0);
    assert.equal(await page.evaluate(()=>window.copied),undefined);
    for (const [result,message] of [['auth','authentication failed'],['timeout','No IP address'],['storage','Could not save Wi-Fi']]){
        await page.fill('#pass','testonly');
        await page.click('#join');
        await page.getByText('Checking Wi-Fi.',{exact:false}).waitFor();
        assert(await page.isHidden('#next'));
        assert.equal(await page.evaluate(()=>window.copied),undefined);
        state=result;
        await page.getByText(message,{exact:false}).waitFor();
        assert(await page.locator('#join').isEnabled());
        assert(await page.locator('#msg').evaluate(el=>el.getBoundingClientRect().top<innerHeight));
    }
    switches=1;
    await page.fill('#pass','testonly');
    await page.click('#join');
    await page.getByText('Rejoin AuxSetup if',{exact:false}).waitFor();
    state='ready 192.168.10.50 86';
    await page.locator('#next').waitFor();
    assert.equal(await page.inputValue('#pass'),'');
    assert.equal(await page.locator('#setupLink').innerText(),setupLink);
    assert(await page.isHidden('#finish'));
    assert.equal(closed,0);
    assert.equal(await page.innerText('#copy'),'Copy link and continue');
    await page.click('#copy');
    await page.locator('#go').waitFor();
    assert.equal(await page.evaluate(()=>window.copied),setupLink);
    assert.equal(await page.getAttribute('#go','href'),setupLink);
    assert.equal(closed,1);
    assert.equal(attempts,4);
    await page.waitForURL(setupLink,{timeout:16000});
    await page.close();
    console.log('PASS DHCP handoff, auth and storage errors, AP reconnect, one-tap copy and IP redirect');
}

async function manualLink(browser) {
    const page=await browser.newPage({locale:'en-US',viewport:{width:320,height:760}});
    page.setDefaultTimeout(6500);
    let ip='192.168.10.50',closes=0;
    await page.addInitScript(()=>{
        Object.defineProperty(navigator,'clipboard',{value:undefined});
        document.execCommand=()=>false;
    });
    await page.route('**/*',async route=>{
        const req=route.request();
        if(req.url()===ap+'/')return route.fulfill({body:source('join.html'),contentType:'text/html'});
        if(req.url()===ap+'/handoff')return route.fulfill({body:'ready '+ip+' 60'});
        assert.equal(req.url(),ap+'/finish');
        assert.equal(req.postData(),ip);
        return route.fulfill(++closes===1?{status:409}:{body:'OK'});
    });
    await page.goto(ap+'/');
    await page.click('#copy');
    await page.getByText('Copying was blocked.',{exact:false}).waitFor();
    assert.equal(await page.innerText('#setupLink'),lan+'/setup');
    assert.equal(closes,0);
    await page.click('#finish');
    await page.getByText('Could not confirm closure.',{exact:false}).waitFor();
    assert(await page.isEnabled('#finish'));
    ip='192.168.10.55';
    await page.getByText('The IP address changed.',{exact:false}).waitFor();
    assert(await page.isHidden('#finish'));
    await page.reload();
    await page.click('#copy');
    await page.locator('#finish').waitFor();
    assert.equal(closes,1);
    assert.equal(await page.innerText('#setupLink'),'http://'+ip+'/setup');
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
    await page.click('#finish');
    await page.locator('#go').waitFor();
    assert.equal(await page.getAttribute('#go','href'),'http://'+ip+'/setup');
    assert.equal(closes,2);
    await page.close();
    console.log('PASS manual copy, close failure, changed IP and reconnect');
}

async function resumeSetup(browser) {
    const page=await browser.newPage({locale:'en-US',viewport:{width:360,height:720}});
    page.setDefaultTimeout(5000);
    let state='armed 2';
    await page.route('**/*',async route=>{
        const req=route.request();
        assert.equal(req.method(),'GET');
        if(req.url()===ap+'/')return route.fulfill({body:source('join.html'),contentType:'text/html'});
        if(req.url()===ap+'/handoff')return route.fulfill({body:state});
        if(req.url()===ap+'/startup')return route.fulfill({body:'READY'});
        assert.equal(req.url(),ap+'/networks');
        return route.fulfill({headers:{'X-Storage':'plain'},body:'-40 0 42'});
    });
    await page.goto(ap+'/');
    await page.getByText('Tap BOOT once',{exact:false}).waitFor();
    assert(await page.isDisabled('#arm'));
    await page.getByText('Confirmation ended.',{exact:false}).waitFor();
    await page.locator('#arm:enabled').waitFor();
    state='ready 192.168.10.50 1';
    await page.reload();
    await page.locator('#go').waitFor();
    assert.equal(await page.getAttribute('#go','href'),lan+'/setup');
    await page.close();
    console.log('PASS restored countdown, expiry and hotspot timeout with no POST');
}

async function startupPage(browser, recovery) {
    const page=await browser.newPage({locale:'en-US',viewport:{width:320,height:740}});
    page.setDefaultTimeout(6500);
    let boot='WAIT 1',writes=0;
    await page.route('**/*',async route=>{
        const req=route.request();
        if(req.method()!=='GET'){writes++;return route.abort();}
        if(req.url()===ap+'/')return route.fulfill({body:source('join.html'),contentType:'text/html'});
        if(req.url()===ap+'/handoff')return route.fulfill({body:'idle'});
        if(req.url()===ap+'/startup')return route.fulfill({body:boot});
        assert.equal(req.url(),ap+'/networks');
        return route.fulfill({headers:{'X-Storage':recovery?'recover':'plain'},body:recovery?'0':'-40 0 42'});
    });
    await page.goto(ap+'/');
    const action=recovery?'#reuse':'#arm';
    if(!recovery){
        await page.locator('#join:enabled').waitFor();
        await page.check('#encrypt');
    }
    await page.getByText('About 1 s left',{exact:false}).waitFor();
    assert(await page.isDisabled(action));
    boot='WAIT 0';
    await page.getByText('Finishing startup',{exact:false}).waitFor();
    await page.waitForTimeout(1100); // Zero is still unconfirmed on the board.
    assert(await page.isDisabled(action));
    if(!recovery){
        await page.uncheck('#encrypt');
        assert(await page.isVisible('#join')&&await page.isEnabled('#join'));
        await page.check('#encrypt');
    }
    boot='READY';
    await page.locator(action+':enabled').waitFor();
    assert.equal(await page.textContent('#startup'),'');
    assert.equal(writes,0);
    await page.close();
    console.log('PASS board-confirmed startup without auto-submit',action);
}

async function storagePage(browser) {
    const page=await browser.newPage({locale:'en-US',viewport:{width:320,height:760}});
    let requested=0, mode='plain';
    await page.route('**/*',async route=>{
        const req=route.request();
        if(req.url()===ap+'/')return route.fulfill({body:source('join.html'),contentType:'text/html'});
        if(req.url()===ap+'/handoff')return route.fulfill({body:'idle'});
        if(req.url()===ap+'/networks')return route.fulfill({headers:{'X-Storage':mode},body:'-40 0 42'});
        if(req.url()===ap+'/startup')return route.fulfill({body:'READY'});
        assert.equal(req.url(),ap+'/encrypt');
        assert.equal(req.postData(),'request');
        assert.equal(req.headers()['x-setup'],'wifi');
        requested++;
        return route.fulfill({body:'BOOT'});
    });
    await page.goto(ap+'/');
    await page.locator('#choice:visible').waitFor();
    assert.equal(await page.isChecked('#encrypt'),false);
    await page.check('#encrypt');
    assert.equal(requested,0);
    assert(await page.isHidden('#join'));
    await page.click('#arm');
    await page.getByText('Tap BOOT once',{exact:false}).waitFor();
    await page.getByText('59 s left',{exact:false}).waitFor();
    assert.equal(requested,1);
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
    mode='encrypted';
    await page.reload();
    await page.getByText('Saved credentials are encrypted.').waitFor();
    assert(await page.isHidden('#choice'));
    assert(await page.isVisible('#join'));
    assert.equal(requested,1);
    await page.close();
    console.log('PASS explicit opt-in, BOOT prompt and reuse on re-enrollment');
}

async function recoveryPage(browser, scenario) {
    const page=await browser.newPage({locale:'en-US',viewport:{width:320,height:740}});
    page.setDefaultTimeout(7000);
    const multiple=scenario==='multiple';
    let calls=0,joins=0,loads=0,mode='recover';
    await page.route('**/*',async route=>{
        const req=route.request();
        if(req.url()===ap+'/'){
            loads++;
            return route.fulfill({body:source('join.html'),contentType:'text/html',
                headers:{'Content-Security-Policy':policy}});
        }
        if(req.url()===ap+'/startup')return route.fulfill({body:'READY'});
        if(req.url()===ap+'/handoff')return route.fulfill({body:joins?'ready 192.168.10.50 85':'idle'});
        if(req.url()===ap+'/networks')return route.fulfill({headers:{'X-Storage':mode},
            body:mode==='recover'?(multiple?'15':'0'):mode==='encrypted'?'-42 0 41':'BLOCKED'});
        assert.equal(req.method(),'POST');
        assert.equal(req.headers()['x-setup'],'wifi');
        assert.equal(req.headers()['content-type'],'application/octet-stream');
        if(req.url()===ap+'/join'){
            assert.equal(mode,'encrypted');
            assert.deepEqual(req.postDataBuffer(),Buffer.from([1,65,...Buffer.from('testonly')]));
            joins++;
            return route.fulfill({status:202,body:'CHECKING'});
        }
        assert.equal(req.url(),ap+'/reuse');
        assert.equal(req.postData(),multiple?'5':'0');
        calls++;
        if(multiple&&calls===1)return route.fulfill({body:'WAIT'});
        if(scenario==='blocked'){
            mode='blocked';
            return route.fulfill({body:'BLOCKED'});
        }
        mode=scenario==='mismatch'?'plain':'encrypted';
        if(scenario==='lost')return route.abort();
        return route.fulfill({body:'ENCRYPTED'});
    });
    await page.goto(ap+'/');
    await page.locator('#recover:visible').waitFor();
    assert.equal(calls,0);
    assert(await page.isHidden('#connect'));
    assert(await page.getByText('another project',{exact:false}).isVisible());
    assert(await page.getByText('No eFuse will be written.',{exact:false}).isVisible());
    assert(!(await page.locator('#recover').innerText()).includes('BOOT'));
    if(multiple){
        assert.equal(await page.inputValue('#slot'),'');
        assert(await page.isDisabled('#reuse'));
        assert.deepEqual(await page.locator('#slot option').allTextContents(),['Select a slot…','KEY1','KEY5']);
        await page.selectOption('#slot','5');
        await page.click('#reuse');
        await page.locator('#reuse:enabled').waitFor();
        assert(await page.isHidden('#connect'));
    }else assert(await page.isHidden('#slot'));
    await page.locator('#reuse:enabled').waitFor();
    // Only one in-flight request even on a double tap.
    await page.evaluate(()=>{const b=document.getElementById('reuse');b.click();b.click();});
    if(scenario==='lost'){
        await page.getByText('Could not confirm reuse.',{exact:false}).waitFor();
        assert(await page.isHidden('#connect') && await page.isDisabled('#reuse'));
        await page.reload();
    }
    if(scenario==='blocked'||scenario==='mismatch'){
        await page.locator('#blocked').waitFor();
        if(scenario==='blocked')await page.reload();
        await page.locator('#blocked').waitFor();
        assert(await page.isHidden('#connect') && await page.isHidden('#recover'));
        assert.equal(joins,0);
    }else{
        await page.getByText('Saved credentials are encrypted.',{exact:true}).waitFor();
        assert(await page.isHidden('#recover') && await page.isHidden('#encrypt'));
        assert.equal(loads,scenario==='lost'?2:1);
        await page.fill('#pass','testonly');
        await page.click('#join');
        await page.locator('#copy').waitFor();
        assert.equal(joins,1);
    }
    assert.equal(calls,multiple?2:1);
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
    await page.close();
    console.log('PASS in-place key reuse',scenario);
}

async function enrollment(browser, scenario, width) {
    const page = await browser.newPage({ viewport: { width, height: 820 }, serviceWorkers: 'block',
        locale: scenario === 'chinese' ? 'zh-CN' : 'en-US' });
    page.setDefaultTimeout(7500);
    const errors = [];
    let loads=0,logins=0;
    const timed=['idle','short-window','storage'].includes(scenario);
    if(timed){
        await page.clock.install({time:new Date('2026-01-01T12:00:00Z')});
        await page.clock.pauseAt(new Date('2026-01-01T12:01:00Z'));
    }
    page.on('pageerror', err => errors.push(err.name));
    let code,release;
    const waiting=new Promise(resolve=>{release=resolve;});
    const batches=[],saves=[];
    let checks = 0, commits = 0, reads = 0;
    const rooms = ['Bedroom', 'Study', 'Guest room'].map((roomName, index) => ({
        roomName, applianceList: [{ applianceCode: String(110000000000011 + index*11),
            name: index === 1 ? 'Desk AC' : roomName, type: '0xac', sn8: 'TEST0001' }]
    }));
    if(scenario==='capacity')for(let i=3;i<9;i++)rooms.push({
        roomName:'Extra '+i,applianceList:[{applianceCode:String(110000000000011+i*11),type:'0xac',sn8:'TEST0001'}]});
    const ids=()=>rooms.map(r=>r.applianceList[0].applianceCode);
    if (scenario === 'same-suffix') rooms[1].applianceList[0].applianceCode = '110000000010011';
    await page.route('**/*', async route => {
        const req = route.request();
        const url = req.url();
        const text = (body, status=200) => route.fulfill({ body, status, contentType: 'text/plain' });
        const html = file => route.fulfill({ body: source(file), contentType: 'text/html; charset=utf-8',
                                             headers: { 'Content-Security-Policy': policy } });
        if (url === lan + '/') {
            if (scenario === 'same-suffix' && reads === 2) errors.push('Reused a single suffix twice');
            if (scenario === 'slow-restart' && reads === 2) errors.push('Accepted pre-reboot status');
            return html(reads >= 2 ? 'status.html' : 'enroll.html');
        }
        if (url === lan + '/status' && req.method() === 'GET') {
            if (req.headers()['x-setup']) errors.push('Session sent to status page');
            reads++;
            if (reads === 1) return route.abort();
            const uptime = scenario === 'slow-restart' && reads === 2 ? 180 : 2;
            const suffix = scenario === 'same-suffix' && reads >= 3 ? '0011' : '0022';
            return text('version=0.0.0 setup_step=0 devices=3 online=1 wifi=1 slot=ota_0 ip=192.168.10.50 ' +
                'chip_temp_c=42.3 wifi_rssi_dbm=-64 uptime_s='+uptime+' aux_off=5 cpu_min_mhz=40 cpu_max_mhz=80 ' +
                'auto_light_sleep=1 heap_internal_free_bytes=96000 poll_s=30 ac1=TEST0001,0011,online ' +
                'ac1_name=Bedroom ac1_room=Bedroom ac2=TEST0002,' + suffix + ',offline ac2_name=Desk%20AC ' +
                'ac2_room=Study ac3=TEST0003,0033,pending ac3_name=%E5%AE%A2%E5%8E%85');
        }
        if (req.headers()['x-setup'] === 'lan' && req.method() === 'POST') {
            assert.equal(req.headers()['content-type'],url.startsWith(lan+'/cloud/')?
                'application/json; charset=utf-8':'application/octet-stream');
            if (url === lan + '/session') return scenario === 'expired-session' ? text('Closed',403) : text('OK');
            if (url === lan + '/cancel') return text('OK');
            if (url === lan + '/cloud/identify') {
                if (scenario === 'limit') return text('Busy', 409);
                if (scenario === 'login') return text('{"code":1234}');
                return text('{"code":0,"data":{"loginId":"test"}}');
            }
            if (url === lan + '/cloud/login') {
                logins++;
                return text('{"code":0,"data":{"mdata":{"accessToken":"example"}}}');
            }
            if (url === lan + '/cloud/appliances') {
                loads++;
                if(!await page.locator('#auth').isHidden() || await page.inputValue('#pw') ||
                   await page.inputValue('#account') || !await page.locator('#message').isVisible())
                    errors.push('Login form not cleared and hidden before listing');
                if(scenario==='retry-list'&&loads===1)return text('Retry',500);
                return text(JSON.stringify({code: 0, data: {homeList: [{homegroupId: 1, roomList: rooms}]}}));
            }
            if (url === lan + '/cloud/homes') return text('{"code":0,"data":{"homeList":[]}}');
            if (url === lan + '/cloud/pairs') {
                const body = req.postDataJSON();
                const pairs = body.applianceCodes[0].endsWith('33') ? [] :
                    [{udpId: body.udpid, token: '11'.repeat(64), key: '22'.repeat(32)}];
                return text(JSON.stringify({code:0,data:{tokenlist:pairs}}));
            }
            if (url === lan + '/verify') {
                checks++;
                const data=req.postDataBuffer(),units=[];
                assert.equal(data[0],2);
                assert(data[1]>0&&data[1]<=8);
                let off=2;
                for(let i=0;i<data[1];i++){
                    units.push(String(data.readBigUInt64LE(off)));
                    off+=17+96*data[off+16];
                    for(let j=0;j<2;j++)off+=1+data[off];
                }
                assert.equal(data.length,off);
                batches.push(units);
                if(units.includes(ids()[1])){
                    assert(data.includes(Buffer.from('Desk AC'))&&data.includes(Buffer.from('Study')));
                }
                if(scenario==='during'||scenario==='cancel-check')await waiting;
                if(scenario==='late-check')return text('EXPIRED');
                if(scenario==='read-error'&&checks===1)return text('Error',500);
                code=String(checks).padStart(32,'a');
                const mask=scenario==='offline'?0:scenario==='invalid-mask'?256:1;
                return text('OK '+mask+' '+code+(scenario==='short-window'?' 15':' 120'));
            }
            if (url === lan + '/commit') {
                const data=req.postDataBuffer();
                assert.equal(data.length,33);
                assert.equal(data.subarray(0,32).toString(),code);
                const units=batches.at(-1);
                assert(data[32]>0&&data[32]<(1<<units.length));
                saves.push(units.filter((_,i)=>data[32]&(1<<i)));
                commits++;
                if(scenario==='lost-save')return route.abort();
                if(scenario==='storage')return text('STORAGE');
                if(scenario==='full'&&commits===1)return text('FULL');
                if(scenario==='capacity')return text('FULL');
                if(scenario==='stale'||(scenario==='expired'&&commits===1))return text('EXPIRED');
                return text('OK');
            }
        }
        errors.push('Unexpected request');
        return route.abort();
    });
    const fits = async () => assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.goto(lan + '/');
    assert.equal(await page.locator('input[type=file]').count(), 0);
    assert(!(await page.locator('body').textContent()).includes('plaintext'));
    assert.match(await page.locator('#auth').textContent(), scenario==='chinese' ? /HTTP/ : /local HTTP/);
    if (scenario === 'chinese') {
        await page.locator('#auth').waitFor();
        assert.equal(await page.locator('html').getAttribute('lang'), 'zh-CN');
        assert.match(await page.innerText('#title'), /美居/);
        await page.click('#login');
        assert.match(await page.innerText('#message'), /账号|帐号/);
        await page.fill('#account', 'example');
        await page.fill('#pw', 'test-only');
        await page.click('#login');
        await page.locator('.check.ok').waitFor();
        const checks = await page.locator('.check').allInnerTexts();
        assert.equal(checks.length, 3);
        assert(checks.every(s => /[一-龥]/.test(s)));
        assert.match(await page.innerText('#choices'), /Desk AC/);
        const boxes=page.locator('#choices input');
        await boxes.nth(1).uncheck();
        await page.click('#langSwitch');
        assert.equal(await page.innerText('#save'),'Save 2 ACs and restart');
        assert.equal(await boxes.nth(1).isChecked(),false);
        assert.match(await page.innerText('#choices'),/Status verified/);
        await page.click('#langSwitch');
        assert.match(await page.innerText('#save'), /2.*重启/);
        assert.equal(loads,1);
        assert.equal(commits, 0);
        await fits();
        await page.click('#save');
        await page.locator('#done').waitFor();
        assert.match(await page.innerText('#title'), /保存/);
        assert.deepEqual(saves, [[ids()[0],ids()[2]]]);
    } else if (scenario === 'expired-session') {
        await page.getByText('Setup expired', { exact: false }).waitFor();
        assert(await page.locator('#auth').isHidden());
    } else if (scenario === 'login' || scenario === 'limit') {
        await page.fill('#account', 'example');
        await page.fill('#pw', 'test-only');
        await page.click('#login');
        await page.getByText(scenario === 'login' ? 'code 1234' : 'Another setup request', { exact: false }).waitFor();
        assert.equal(await page.inputValue('#pw'), '');
        assert(await page.evaluate(() => document.querySelector('#message').nextElementSibling.id === 'login'));
    } else if (scenario === 'cancel') {
        await page.click('#cancel');
        await page.getByText('Setup cancelled').waitFor();
        assert.equal(commits, 0);
    } else {
        await page.fill('#account','example');
        await page.fill('#pw','test-only');
        await page.click('#login');
        if(scenario==='retry-list'){
            await page.locator('#retryList').waitFor();
            assert(await page.locator('#auth').isHidden());
            await page.click('#retryList');
        }
        await page.locator('#save').waitFor();
        assert.equal(logins,1);
        assert.equal(loads,scenario==='retry-list'?2:1);
        assert.equal(await page.locator('#test,#review,#clock').count(),0);
        const boxes=page.locator('#choices input');
        assert.equal(await page.locator('#choices input:checked').count(),rooms.length);
        assert.equal(await page.locator('.identity').first().innerText(), 'Bedroom\n110000000000011');
        assert((await page.locator('.identity').nth(1).innerText()).includes('Study · Desk AC'));
        await fits();
        assert.equal(commits,0);
        if(scenario==='capacity'){
            assert(await page.isDisabled('#save'));
            assert.equal(checks,0);
            await boxes.first().uncheck();
            await page.getByText('Status verified',{exact:true}).waitFor();
            await boxes.nth(1).uncheck();
            await boxes.first().check();
            await page.click('#save');
            await page.getByText('eight ACs in total',{exact:false}).waitFor();
            assert.equal(checks,2);
            assert.deepEqual(saves,[ids().filter((_,i)=>i!==1)]);
        }else if(scenario==='late-check'||scenario==='invalid-mask'){
            await page.getByText(scenario==='late-check'?'Setup expired':'Could not verify',{exact:false}).waitFor();
            assert.equal(await page.locator('.check.ok').count(),0);
            assert.equal(commits,0);
        }else if(scenario==='cancel-check'){
            await page.getByText('Checking…',{exact:true}).first().waitFor();
            await page.click('#cancel');
            release();
            await page.getByText('Setup cancelled').waitFor();
            assert.equal(commits,0);
        }else{
            const save=page.locator('#save');
            let expected=ids();
            if(scenario==='during'){
                await page.getByText('Checking…',{exact:true}).first().waitFor();
                await boxes.nth(1).uncheck();
                assert.equal(await save.innerText(),'Save 2 ACs and restart');
                expected=[ids()[0],ids()[2]];
                await save.click();
                assert(await boxes.first().isDisabled());
                assert.equal(commits,0);
                release();
            }else{
                if(scenario==='read-error'){
                    await page.getByText('Controller request failed',{exact:false}).waitFor();
                    assert.equal(await page.locator('.check.ok').count(),0);
                }else{
                    await page.locator('.check').filter({hasText:'No LAN reply'}).first().waitFor();
                    assert.deepEqual(await page.locator('.check').allTextContents(),[
                        scenario==='offline'?'No LAN reply':'Status verified','No LAN reply','Missing credentials']);
                    assert(await page.isVisible('#offline-note')&&await page.isVisible('#missing-note'));
                    assert.equal(await save.innerText(),'Save 3 ACs and restart');
                    await fits();
                }
                if(timed){
                    await page.clock.fastForward(40000);
                    assert.equal(commits,0);
                    if(scenario==='idle'){
                        await page.clock.fastForward(600000);
                        assert.equal(commits,0);
                        assert.equal(checks,1);
                        assert.deepEqual(errors,[]);
                        await page.close();
                        console.log('PASS no unattended save after sign-in');
                        return;
                    }
                    await page.clock.resume();
                }
                if(['expired','short-window','stale'].includes(scenario)){
                    for(const box of await boxes.all())await box.uncheck();
                    assert(await save.isDisabled());
                    await boxes.nth(1).check();
                    expected=[ids()[1]];
                    assert.equal(await save.innerText(),'Save 1 AC and restart');
                }
                await save.click();
            }
            if(scenario==='storage'||scenario==='lost-save'||scenario==='stale'){
                const explanation=scenario==='storage'?'verify the settings in flash':
                    scenario==='lost-save'?'did not confirm the save':'Selection expired';
                await page.getByText(explanation,{exact:false}).waitFor();
                assert(await page.isHidden('#done'));
                assert.equal(reads,0);
                assert.equal(commits,scenario==='stale'?2:1);
                for(const group of saves)assert.deepEqual(group,expected);
            }else{
                if(scenario==='full'){
                    await page.getByText('eight ACs in total',{exact:false}).waitFor();
                    assert(await page.isHidden('#done'));
                    await boxes.nth(2).uncheck();
                    expected=ids().slice(0,2);
                    await save.click();
                }
                await page.getByText('Settings saved').waitFor();
                if(['expired','short-window','read-error'].includes(scenario))assert.equal(checks,2);
                if(scenario==='during'||scenario==='full')assert.equal(checks,1);
                assert.deepEqual(saves.at(-1),expected);
                if(scenario==='expired')assert.deepEqual(saves[0],expected);
                await page.locator('#live').waitFor();
                assert(reads>=2);
                assert.equal(commits,['full','expired'].includes(scenario)?2:1);
                assert.equal(page.url(),lan+'/');
                assert.equal(await page.locator('#units .row').first().locator('span').first().textContent(),'Bedroom');
                assert((await page.textContent('#units')).includes('Study · Desk AC'));
                assert((await page.textContent('#units')).includes('客厅'));
                assert.equal(await page.textContent('#online'),'1 / 3');
                await page.click('#help summary');
                assert((await page.textContent('#help')).includes('10 seconds'));
            }
        }
    }
    await fits();
    assert.deepEqual(errors, []);
    await page.close();
    console.log('PASS', scenario, width);
}


const before='chip=ESP32-S3 version=0.4.0 slot=ota_0 setup_step=0 uptime_s=60 devices=1 wifi=1 pairs=2 online=1 ac1=00000000,1234,online';
// Deliberately use English-looking names that must never pass through the translator.
async function languages(browser) {
  const page = await browser.newPage({locale:'zh-CN',viewport:{width:320,height:780}});
  page.setDefaultTimeout(6000);
  const errors=[];
  let phase='idle';
  const ac=before +
    ' ac1_name=Online ac1_room=Online storage=encrypted storage_slot=3 ac1_seen_s=55 ac1_aux_off=2' +
    ' ac1_power=1 ac1_mode=4 ac1_aux_heating=0 ac1_target_c=24.5 ac1_timer_off_min=21 ac1_fan=102 ac1_swing=12' +
    ' updates=idle boot_ready=1 upload_s=0';
  const html=file=>({body:source(file),contentType:'text/html; charset=utf-8',headers:{'Content-Security-Policy':policy}});
  page.on('pageerror',e=>errors.push(e.message));
  await page.route('**/*',route=>{
    const req=route.request(),url=req.url();
    if(req.method()==='GET'){
      if(url===ap+'/')return route.fulfill(html('join.html'));
      if(url===ap+'/handoff')return route.fulfill({body:phase});
      if(url===ap+'/networks')return route.fulfill({headers:{'X-Storage':'plain'},body:'-39 0 4f6e6c696e65'});
      if(url===ap+'/startup')return route.fulfill({body:'WAIT 4'});
      if(url===lan+'/')return route.fulfill(html('status.html'));
      if(url===lan+'/status')return route.fulfill({body:ac});
    }
    errors.push('Unexpected request '+url);
    return route.abort();
  });
  const lang=()=>page.locator('html').getAttribute('lang');
  const fits=async()=>assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  await page.goto(ap+'/');
  await page.locator('#join:enabled').waitFor();
  assert.equal(await lang(),'zh-CN');
  assert.match(await page.innerText('#title'),/[一-龥]/);
  assert.match(await page.innerText('#networks'),/Online/);
  await page.fill('#pass','short');
  await page.click('#join');
  assert.match(await page.innerText('#msg'),/密码/);
  await page.click('#langSwitch');
  assert.equal(await lang(),'en');
  assert.equal(await page.inputValue('#pass'),'short');
  assert.match(await page.innerText('#msg'),/password/);
  await page.click('#langSwitch');
  await page.check('#encrypt');
  await page.locator('#startup').filter({hasText:/4\s*秒/}).waitFor();
  assert.match(await page.innerText('#explain'),/永久|不可/);
  assert(await page.isDisabled('#arm'));
  await fits();
  phase='ready 192.168.10.50 80';
  await page.reload();
  await page.locator('#next').waitFor();
  assert.equal(await page.innerText('#setupLink'),lan+'/setup');
  assert.match(await page.innerText('#copy'),/复制/);
  await fits();
  await page.goto(lan+'/');
  await page.click('#ac1 summary');
  assert.equal(await lang(),'zh-CN');
  const acText=await page.innerText('#ac1');
  for(const pattern of [/Online/,/制热/,/电辅热/,/24\.5°C/,/21\s*分钟/,/今天/])assert.match(acText,pattern);
  assert.match(await page.innerText('#board'),/加密.*KEY3/);
  await page.click('#manual summary');
  assert.match(await page.innerText('#window'),/BOOT/);
  assert.match(await page.innerText('#manual'),/凭据|凭证/);
  assert(await page.isDisabled('#send'));
  await fits();
  await page.click('#langSwitch');
  assert.match(await page.innerText('#ac1'),/Disabled/);
  assert.match(await page.innerText('#manual'),/Locked/);
  assert(await page.isDisabled('#send'));
  await page.reload();
  assert.equal(await lang(),'en');
  await page.evaluate(()=>sessionStorage.clear());
  for (const [preferences,expected] of [[['zh-Hant-TW'],'zh-CN'],[['fr','zh-Hans'],'zh-CN'],[['en-GB','zh'],'en'],[['de'],'en']]){
    await page.addInitScript(langs=>{
      Object.defineProperty(window,'sessionStorage',{configurable:true,get(){throw Error('Unavailable')}});
      Object.defineProperty(navigator,'languages',{value:langs,configurable:true});
      Object.defineProperty(navigator,'language',{value:langs[0],configurable:true});
    },preferences);
    await page.reload();
    await page.locator('#live').waitFor();
    assert.equal(await lang(),expected,preferences.join(','));
  }
  assert.deepEqual(errors,[]);
  await page.close();
  console.log('PASS locale negotiation, mobile setup, storage, AC settings and OTA');
}

async function activityPage(browser) {
  const page = await browser.newPage({locale:'en-US',viewport:{width:320,height:780},timezoneId:'Asia/Shanghai'});
  await page.clock.setFixedTime(new Date('2026-05-12T00:00:45+08:00'));
  page.setDefaultTimeout(7000);
  const base = before.replace('uptime_s=60', 'uptime_s=120') +
    ' ac1_name=Bedroom ac1_seen_s=118 ac1_aux_off=2 ac1_last_aux_off_s=106' +
    ' ac1_last_on_s=90 ac1_last_off_s=5 ac1_last_temp_s=104 ac1_temp_from_c=23.0 ac1_temp_to_c=24.5';
  let status = base + ' storage=encrypted storage_slot=0 ac1_power=1 ac1_mode=4 ac1_aux_heating=0 ac1_target_c=24.5' +
    ' ac1_room_c=20.6 ac1_fan=102 ac1_swing=12 ac1_timer_off_min=21';
  await page.route('**/*', route => {
    const request = route.request();
    assert.equal(request.method(),'GET');
    if (request.url()==='http://localhost/') return route.fulfill({body:source('status.html'),contentType:'text/html'});
    assert.equal(request.url(),'http://localhost/status');
    return route.fulfill({body:status});
  });
  await page.goto('http://localhost/');
  await page.click('#ac1 summary');
  const storage = page.locator('#board .row').filter({hasText:'Credential storage'}).locator('span').last();
  assert.equal(await storage.innerText(),'Encrypted · KEY0');
  const text = () => page.locator('#ac1').innerText();
  const live = await text();
  for (const part of ['Heat · 24.5°C','Disabled','20.6°C','Auto · Vertical','21 min','23°C → 24.5°C',
                       'Today 00:00:15','23:58:50','Today 00:00:29','Today 00:00:31','Today 00:00:43']) {
    assert(live.includes(part),part);
  }
  assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  status = status.replace('uptime_s=120', 'uptime_s=unknown').replace('storage_slot=0','storage_slot=5');
  await page.click('#refresh');
  await page.locator('#ac1 span').filter({hasText:/^—$/}).first().waitFor();
  assert(!(await text()).includes('Invalid Date'));
  assert.equal(await storage.innerText(),'Encrypted · KEY5');
  status = base.replace(',online',',offline') + ' storage=encrypted storage_slot=6';
  await page.click('#refresh');
  await page.locator('#ac1 summary').filter({hasText:'Offline'}).waitFor();
  assert.equal(await storage.innerText(),'Unavailable');
  const offline = await text();
  assert(offline.includes('Today 00:00:31') && !offline.includes('Disabled') && !offline.includes('20.6°C'));
  status = before + ' storage=plain ac1_name=Bedroom ac1_seen_s=0 ac1_power=0 ac1_aux_off=0 ac1_timer_on_min=35';
  await page.click('#refresh');
  await page.locator('#ac1 summary').filter({hasText:'Online'}).waitFor();
  assert.equal(await storage.innerText(),'Plaintext in flash');
  assert((await text()).includes('35 min') && !(await text()).includes('→'));
  assert.equal(await page.locator('#ac1 span').filter({hasText:/^—$/}).count(),4);
  await page.close();
  console.log('PASS storage slot, plaintext, AC activity, local dates, offline, refresh and restart');
}


async function updates(browser,chip) {
  const page = await browser.newPage({locale:'en-US',viewport:{width:320,height:760}});
  page.setDefaultTimeout(8000);
  let ready=0,seconds=0,state='idle', checks=0, confirms=0, installs=0;
  const unexpected=[];
  page.on('dialog', async d=>{confirms++; await d.dismiss();});
  await page.route('**/*', route=>{
    const r=route.request(), url=r.url();
    if(url===lan+'/') return route.fulfill({body:source('status.html'),contentType:'text/html',
      headers:{'Content-Security-Policy':policy}});
    if(url===lan+'/status' && r.method()==='GET') return route.fulfill({
      body:before.replace('ESP32-S3',chip)+' boot_ready='+ready+' updates='+state+' upload_s='+seconds+' latest=0.4.1'
    });
    if(url===lan+'/firmware/check' && r.method()==='POST' && /^\d{10}$/.test(r.postData())
       && r.headers()['x-aux-guard']==='update'){
      state='available';checks++;return route.fulfill({body:'OK'});
    }
    if(url===lan+'/firmware/install' && r.method()==='POST' && r.postData()==='0.4.1'){
      state='idle';installs++;return route.fulfill({body:'OK'});
    }
    unexpected.push(r.method()+' '+url);return route.abort();
  });
  await page.goto(lan+'/');
  await page.click('#manual summary');
  await page.getByText('Wait for startup confirmation',{exact:false}).waitFor();
  assert(await page.locator('#check').isDisabled());
  assert(await page.locator('#image').isDisabled());
  ready=1;
  await page.click('#refresh');
  await page.locator('#image:enabled').waitFor();
  const file=Buffer.alloc(320);
  file[0]=0xe9;file[12]=chip==='ESP32-C3'?5:9;file[23]=1;file.writeUInt32LE(0xabcd5432,32);
  const select=()=>page.setInputFiles('#image',{name:'test.ota.bin',mimeType:'application/octet-stream',buffer:file});
  await select();
  await page.getByText('Locked',{exact:false}).waitFor();
  assert(await page.locator('#send').isDisabled());
  await page.click('#check');
  await page.locator('#install:enabled').waitFor();
  await page.click('#install'); // dismiss, no request
  assert.equal(checks,1);
  seconds=600;
  await page.click('#refresh');
  await page.locator('#send:enabled').waitFor();
  assert(await page.locator('#window').innerText().then(s=>s.includes('One upload')));
  assert(await page.evaluate(()=>{
    const before=expires;
    document.getElementById('langSwitch').click();
    return before===expires;
  }));
  assert.equal(await page.innerText('#filename'),'test.ota.bin');
  assert.match(await page.innerText('#window'),/剩余/);
  assert.match(await page.innerText('#install'),/安装.*0.4.1/);
  assert(await page.locator('#send').isEnabled());
  await page.click('#send'); // dismiss, no upload
  await page.click('#langSwitch');
  assert.equal(confirms,2);
  assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  file[12]=chip==='ESP32-C3'?9:5;
  await select();
  await page.getByText('Select an '+chip+' OTA application',{exact:false}).waitFor();
  assert(await page.locator('#send').isDisabled());
  seconds=0;
  await page.click('#refresh');
  await page.getByText('Locked',{exact:false}).waitFor();
  page.removeAllListeners('dialog');
  page.once('dialog',d=>d.accept());
  await page.click('#install');
  await page.getByText('or was rolled back',{exact:false}).waitFor();
  assert.equal(installs,1);
  assert.deepEqual(unexpected,[]);
  await page.close();
  console.log('PASS',chip,'startup check, update cancellation, physical gate, wrong chip and mobile width');
}

(async()=>{
    const browser=await chromium.launch(process.env.BROWSER_CHANNEL?{channel:process.env.BROWSER_CHANNEL}:{});
    try {
        await Promise.all(['single','multiple','lost','blocked','mismatch'].map(s=>recoveryPage(browser,s)));
        await Promise.all([resumeSetup(browser),startupPage(browser,true),startupPage(browser,false)]);
        await Promise.all([languages(browser),join(browser),manualLink(browser),storagePage(browser),activityPage(browser),updates(browser,'ESP32-S3'),updates(browser,'ESP32-C3')]);
        for(const group of [['login','expired-session','limit','cancel','chinese'],['full','storage','late-check','capacity','idle'],['offline','expired','same-suffix','during','cancel-check','slow-restart'],
          ['read-error','retry-list','short-window','stale','invalid-mask','lost-save']])
            await Promise.all(group.map(s=>enrollment(browser,s,s==='offline'?1024:360)));
    } finally { await browser.close(); }
})();
