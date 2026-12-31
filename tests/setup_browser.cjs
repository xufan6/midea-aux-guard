// Optional offline browser test. Run tools/prepare_web.py first.
// All requests are intercepted. Never use a real account, clipboard or Wi-Fi.
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const source = file => fs.readFileSync(path.join(__dirname, '..', 'main', file), 'utf8');
const ap = 'http://192.168.4.1';
const lan = 'http://192.168.10.50';
const policy = "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; " +
    "frame-ancestors 'none'; form-action 'none'; base-uri 'none'; connect-src 'self'";

async function join(browser) {
    const page = await browser.newPage({viewport:{width:320,height:760}});
    page.setDefaultTimeout(8000);
    let rescanned=false, attempts=0;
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
        if (url===ap+'/networks') return route.fulfill({body:rescanned?'-50 0 41\n-40 0 42':'-60 0 42\n-45 0 41'});
        assert.equal(req.method(),'POST');
        assert.equal(req.headers()['x-setup'],'wifi');
        assert.equal(req.headers()['content-type'],'application/octet-stream');
        if (url===ap+'/rescan') rescanned=true;
        else {
            assert.equal(url,ap+'/join');
            assert.deepEqual(req.postDataBuffer(),Buffer.from([1,66,...Buffer.from('testonly')]));
            if (++attempts===1) return route.fulfill({status:400});
        }
        return route.fulfill({body:'OK'});
    });
    await page.goto(ap+'/');
    const selected=()=>page.locator('#networks option:checked').getAttribute('data-ssid');
    await page.getByText('Strongest selected.',{exact:false}).waitFor();
    assert.equal(await selected(),'A');
    const setupLink='http://midea-aux-guard.local/setup';
    assert.equal(await page.locator('#setupLink').innerText(), setupLink);
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
    await page.click('#scan');
    await page.locator('#scan:enabled').waitFor();
    assert.equal(await selected(),'B');
    await page.fill('#pass','short');
    await page.click('#join');
    await page.getByText('Check your Wi-Fi password.').waitFor();
    assert.equal(attempts,0);
    assert.equal(await page.evaluate(()=>window.copied),undefined);
    await page.fill('#pass','testonly');
    await page.click('#join');
    assert.equal(await page.evaluate(()=>window.copied),setupLink);
    await page.getByText('Could not save.',{exact:false}).waitFor();
    await page.click('#join');
    await page.locator('#next').waitFor();
    assert.equal(await page.inputValue('#pass'),'');
    assert.equal(await page.locator('#go').getAttribute('href'),'http://midea-aux-guard.local/setup');
    await page.reload();
    await page.getByText('Strongest selected.',{exact:false}).waitFor();
    await page.evaluate(()=>window.blockCopy=true);
    await page.fill('#pass','testonly');
    await page.click('#join');
    await page.getByText('Copying was blocked.',{exact:false}).waitFor();
    assert.equal(attempts,2);
    assert.equal(await page.locator('#join').innerText(),'Connect');
    assert.equal(await page.inputValue('#pass'),'testonly');
    await page.click('#join');
    await page.locator('#next').waitFor();
    assert.equal(attempts,3);
    await page.close();
    console.log('PASS Wi-Fi selection, rescan, errors and handoff');
}

async function enrollment(browser, scenario, width) {
    const page = await browser.newPage({ viewport: { width, height: 820 }, serviceWorkers: 'block' });
    page.setDefaultTimeout(7500);
    const errors = [];
    let loads=0,logins=0;
    const timed=['auto','interaction','back','short-window','storage'].includes(scenario);
    if(timed){
        await page.clock.install({time:new Date('2026-01-01T12:00:00Z')});
        await page.clock.pauseAt(new Date('2026-01-01T12:01:00Z'));
    }
    page.on('pageerror', err => errors.push(err.name));
    const code = 'cd'.repeat(16);
    let checks = 0, commits = 0, reads = 0;
    const rooms = ['Bedroom', 'Study', 'Guest room'].map((roomName, index) => ({
        roomName, applianceList: [{ applianceCode: String(110000000000011 + index*11),
            name: index === 1 ? 'Desk AC' : roomName, type: '0xac', sn8: 'TEST0001' }]
    }));
    if (scenario === 'same-suffix') rooms[1].applianceList[0].applianceCode = '110000000010011';
    await page.route('**/*', async route => {
        const req = route.request();
        const url = req.url();
        const text = (body, status=200) => route.fulfill({ body, status, contentType: 'text/plain' });
        const html = file => route.fulfill({ body: source(file), contentType: 'text/html; charset=utf-8',
                                             headers: { 'Content-Security-Policy': policy } });
        if (url === lan + '/') {
            if (scenario === 'same-suffix' && reads === 2) errors.push('Reused a single suffix twice');
            return html(reads >= 2 ? 'status.html' : 'enroll.html');
        }
        if (url === lan + '/status' && req.method() === 'GET') {
            if (req.headers()['x-setup']) errors.push('Session sent to status page');
            reads++;
            if (reads === 1) return route.abort();
            const suffix = scenario === 'same-suffix' && reads >= 3 ? '0011' : '0022';
            return text('version=0.0.0 setup_step=0 devices=3 online=1 wifi=1 slot=ota_0 ip=192.168.10.50 ' +
                'chip_temp_c=42.3 wifi_rssi_dbm=-64 uptime_s=80 aux_off=5 cpu_min_mhz=40 cpu_max_mhz=80 ' +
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
                const data = req.postDataBuffer();
                if (data[0] !== 2 || data[1] !== 3 || !data.includes(Buffer.from('Desk AC')) ||
                    !data.includes(Buffer.from('Study'))) errors.push('Missing AC labels');
                if (scenario === 'full') return text('FULL');
                if (scenario === 'late-review') return text('EXPIRED');
                return text('OK ' + (scenario === 'offline' ? 0 : 1) + ' ' + code + (scenario==='short-window'?' 15':' 120'));
            }
            if (url === lan + '/commit' && req.postData() === code) {
                commits++;
                if (scenario === 'storage') return text('STORAGE');
                return text(commits === 1 && scenario === 'expired' ? 'EXPIRED' : 'OK');
            }
        }
        errors.push('Unexpected request');
        return route.abort();
    });
    const fits = async () => assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.goto(lan + '/');
    assert.equal(await page.locator('input[type=file]').count(), 0);
    if (scenario === 'expired-session') {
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
        await page.locator('#test').waitFor();
        assert.equal(logins,1);
        assert.equal(loads,scenario==='retry-list'?2:1);
        assert.equal(await page.locator('.identity').first().innerText(), 'Bedroom\n110000000000011');
        assert((await page.locator('.identity').nth(1).innerText()).includes('Study · Desk AC'));
        await fits();
        await page.click('#test');
        if (scenario === 'full' || scenario === 'late-review') {
            await page.getByText(scenario === 'full' ? 'eight ACs in total' : 'Setup expired', { exact: false }).waitFor();
            assert.equal(commits, 0);
        } else {
            await page.locator('#review').waitFor();
            if(scenario==='short-window'){
                assert.match(await page.locator('#clock').innerText(),/^Save now/);
                await page.clock.runFor(31000);
                await page.getByText('Read AC status again',{exact:true}).waitFor();
                assert.equal(commits,0);
            }else{
                assert.match(await page.locator('#clock').innerText(),/^Saving and restarting in (30|29) s$/);
            }
            assert.equal(await page.locator('#review-summary').innerText(),'Ready to save 3 ACs.');
            await fits();
            assert.equal(await page.locator('#readings .row').count(), 3);
            assert(await page.locator('#offline-note').isVisible());
            assert(await page.locator('#missing-note').isVisible());
            if(scenario==='back'||scenario==='short-window'){
                await page.click('#back');
                await page.clock.runFor(32000);
                assert.equal(commits,0);
                assert.deepEqual(errors,[]);
                await page.close();
                console.log('PASS',scenario,width);
                return;
            }
            if(timed){
                await page.clock.runFor(20000);
                if(scenario==='interaction'){
                    await page.dispatchEvent('#readings','pointerdown');
                    await page.clock.runFor(20000);
                }
                await page.clock.runFor(9999);
                assert.equal(commits,0);
                await page.clock.runFor(1);
                await page.clock.resume();
            }else await page.click('#save');
            if (scenario === 'expired') {
                await page.getByText('Read AC status again', { exact: true }).click();
                await page.getByText('Save and restart', { exact: true }).click();
                assert.equal(checks, 2);
            }
            if (scenario === 'storage') {
                await page.getByText('verify the settings in flash', { exact: false }).waitFor();
                assert(await page.locator('#done').isHidden());
                assert.equal(reads, 0);
                await page.clock.fastForward(35000);
                assert.equal(commits,1);
            } else {
                await page.getByText('Settings saved').waitFor();
                await page.locator('#live').waitFor();
                assert(reads >= 2);
                assert.equal(commits,scenario==='expired'?2:1);
                assert.equal(page.url(), lan + '/');
                assert.equal(await page.locator('#units .row').first().locator('span').first().textContent(),'Bedroom');
                assert((await page.textContent('#units')).includes('Study · Desk AC'));
                assert((await page.textContent('#units')).includes('客厅'));
                assert.equal(await page.textContent('#online'), '1 / 3');
                assert((await page.textContent('#board')).includes('aux heat'));
                await page.click('#help summary');
                assert((await page.textContent('#help')).includes('10–60 seconds'));
            }
        }
    }
    await fits();
    assert.deepEqual(errors, []);
    await page.close();
    console.log('PASS', scenario, width);
}


const before='chip=ESP32-S3 version=0.4.0 slot=ota_0 setup_step=0 uptime_s=60 devices=1 wifi=1 pairs=2 online=1 ac1=00000000,1234,online';
async function activityPage(browser) {
  const page = await browser.newPage({viewport:{width:320,height:780},timezoneId:'Asia/Shanghai'});
  await page.clock.setFixedTime(new Date('2026-05-12T00:00:45+08:00'));
  page.setDefaultTimeout(7000);
  const base = before.replace('uptime_s=60', 'uptime_s=120') +
    ' ac1_name=Bedroom ac1_seen_s=118 ac1_aux_off=2 ac1_last_aux_off_s=106' +
    ' ac1_last_on_s=90 ac1_last_off_s=5 ac1_last_temp_s=104 ac1_temp_from_c=23.0 ac1_temp_to_c=24.5';
  let status = base + ' ac1_power=1 ac1_mode=4 ac1_aux_heating=0 ac1_target_c=24.5' +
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
  const text = () => page.locator('#ac1').innerText();
  const live = await text();
  for (const part of ['Heat · 24.5°C','Disabled','20.6°C','Auto · Vertical','21 min','23°C → 24.5°C',
                       'Today 00:00:15','23:58:50','Today 00:00:29','Today 00:00:31','Today 00:00:43']) {
    assert(live.includes(part),part);
  }
  assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  status = status.replace('uptime_s=120', 'uptime_s=unknown');
  await page.click('#refresh');
  await page.locator('#ac1 span').filter({hasText:/^—$/}).first().waitFor();
  assert(!(await text()).includes('Invalid Date'));
  status = base.replace(',online',',offline');
  await page.click('#refresh');
  await page.locator('#ac1 summary').filter({hasText:'Offline'}).waitFor();
  const offline = await text();
  assert(offline.includes('Today 00:00:31') && !offline.includes('Disabled') && !offline.includes('20.6°C'));
  status = before + ' ac1_name=Bedroom ac1_seen_s=0 ac1_power=0 ac1_aux_off=0 ac1_timer_on_min=35';
  await page.click('#refresh');
  await page.locator('#ac1 summary').filter({hasText:'Online'}).waitFor();
  assert((await text()).includes('35 min') && !(await text()).includes('→'));
  assert.equal(await page.locator('#ac1 span').filter({hasText:/^—$/}).count(),4);
  await page.close();
  console.log('PASS AC activity, local dates, offline, refresh and restart');
}


async function updates(browser,chip) {
  const page = await browser.newPage({viewport:{width:320,height:760}});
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
  await page.click('#send'); // dismiss, no upload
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
        await Promise.all([join(browser),activityPage(browser),updates(browser,'ESP32-S3'),updates(browser,'ESP32-C3')]);
        for(const group of [['login','expired-session','limit','cancel'],['full','storage','late-review'],['offline','expired','same-suffix'],['auto','interaction','retry-list','short-window','back']])
            await Promise.all(group.map(s=>enrollment(browser,s,s==='offline'?1024:360)));
    } finally { await browser.close(); }
})();
