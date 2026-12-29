// Run after packaging. Both transports use test data, never a real port or LAN.
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const read = file => fs.readFileSync(file);
const site = '_site/';
const tag = read(site+'index.html').toString().match(/usb-(v\d+\.\d+\.\d+)\.js/)[1];
const ota = 'midea-aux-guard-s3-' + tag + '-ota.bin';
const bytes = read(site + ota);
const build = bytes.subarray(176,184).toString('hex');
const version = bytes.subarray(48,80).toString().split('\0')[0];
const codeBytes = Buffer.alloc(64, 45);
const before = 'version=' + version + ' build=' + build + ' slot=ota_0 ota=1 usb_ota=1 board=' +
  codeBytes.subarray(0,8).toString('hex') + ' portal=0 setup=locked setup_step=0 uptime_s=60 ' +
  'devices=1 wifi=1 pairs=2 online=1 ac1=00000000,1234,online';
const after = before.replace('ota_0', 'ota_1');
const launch = process.env.BROWSER_CHANNEL ? {channel:process.env.BROWSER_CHANNEL} : {};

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
    if (request.url()==='http://localhost/') return route.fulfill({body:read('main/status.html'),contentType:'text/html'});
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

async function statusPage(browser) {
  const page = await browser.newPage({viewport:{width:340,height:800}});
  page.setDefaultTimeout(9000);
  let posts = 0, current = before;
  await page.route('**/*', async route => {
    const r = route.request();
    const respond = (body, status = 200, contentType = 'text/plain') =>
      route.fulfill({body, status, contentType});
    if (r.url() === 'http://localhost/') return respond(read('main/status.html'), 200, 'text/html');
    if (r.url() === 'http://localhost/status') return current ? respond(current) : route.abort();
    assert.equal(r.url(), 'http://localhost/firmware');
    assert.equal(r.method(), 'POST');
    assert.equal(r.headers().authorization, 'Bearer ' + codeBytes.subarray(32).toString('hex'));
    assert.equal(r.headers()['x-guard-pin'], codeBytes.subarray(0,32).toString('hex'));
    if (++posts === 1) return respond('Unauthorized',401);
    return respond('Update verified');
  });
  await page.goto('http://localhost/');
  await page.waitForSelector('#upgrade');
  current = null;
  await page.click('#refresh');
  await page.locator('#message').filter({hasText:'last known status'}).waitFor();
  assert(await page.evaluate(() => document.querySelector('#message').getBoundingClientRect().bottom <=
    document.querySelector('#summary').getBoundingClientRect().top));
  current = before;
  await page.click('#refresh');
  await page.locator('#message').filter({hasText:'last known status'}).waitFor({state:'hidden'});
  await page.click('#upgrade summary');
  const submit = async (name, data) => {
    await page.setInputFiles('#firmware',{name, mimeType:'application/octet-stream', buffer:data});
    await page.fill('#code', 'AG1-' + codeBytes.toString('base64url'));
    await page.click('#install');
  };
  const wait = text => page.locator('#result').filter({hasText:text}).waitFor();
  await submit(ota, read(site + ota.replace('-ota.bin','-factory.bin')));
  await wait('Choose the Midea');
  assert.equal(posts,0);
  await submit(ota,bytes);
  await wait('Update code rejected');
  assert.equal(await page.inputValue('#code'),'');
  await submit(ota,bytes);
  await wait('Waiting for restart');
  await page.waitForTimeout(2300);
  assert(!(await page.innerText('#result')).includes('Verified after'));
  current = after;
  await wait('Verified after restart');
  assert.equal(posts,2);
  assert.equal(await page.inputValue('#code'),'');
  assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
  await page.close();
  console.log('PASS HTTP authorization, wrong image and same-version readback');
}

async function usbPage(browser) {
  const page = await browser.newPage();
  page.setDefaultTimeout(10000);
  await page.route('**/*', route => {
    const file = new URL(route.request().url()).pathname.slice(1);
    if (file === '') return route.fulfill({body:read(site+'index.html'),contentType:'text/html'});
    if (file === ota) return route.fulfill({body:bytes,contentType:'application/octet-stream'});
    if (file === 'usb-v'+version+'.js') return route.fulfill({body:read(site+file),contentType:'text/javascript'});
    return route.fulfill({body:'',contentType:'text/javascript'});
  });
  await page.addInitScript(({before,after}) => {
    let total=0, count=0, starting=true;
    const chunks=[];
    const port = {
      async open() {
        let reply;
        this.readable = new ReadableStream({start(c){reply=value=>c.enqueue(new TextEncoder().encode(value+'\n'));}});
        this.writable = new WritableStream({write(data) {
          const [cmd,arg]=new TextDecoder().decode(data).trim().split(' ');
          if(cmd==='STATUS' && starting) {
            starting=false;
            return reply('MIDEA_STATUS '+arg+' '+before.replace('usb_ota=1','usb_ota=0'));
          }
          if(cmd==='STATUS') return reply('MIDEA_STATUS '+arg+' '+(total && count===total ? after : before));
          if(cmd==='FW_BEGIN') total=Number(arg);
          else if(cmd==='FW_DATA') {
            const part=Uint8Array.from(atob(arg), c=>c.charCodeAt(0));
            chunks.push(part);
            count+=part.length;
          } else throw Error('Unexpected serial command');
          reply(count===total?'MIDEA_OK reboot':'MIDEA_OK next '+count);
        }});
      },
      async close(){}
    };
    window.transferred=async()=>[...new Uint8Array(await crypto.subtle.digest('SHA-256',await new Blob(chunks).arrayBuffer()))];
    Object.defineProperty(navigator,'serial',{value:{requestPort:async()=>port}});
  },{before,after});
  await page.goto('http://localhost/');
  page.once('dialog', dialog=>dialog.accept());
  await page.click('#usb');
  await page.locator('#progress').filter({hasText:'Verified after restart'}).waitFor();
  assert.deepEqual(Buffer.from(await page.evaluate(()=>window.transferred())),require('node:crypto').createHash('sha256').update(bytes).digest());
  await page.close();
  console.log('PASS USB application-only transfer, reboot and slot readback');
}
(async()=>{
  const browser = await chromium.launch(launch);
  try { await activityPage(browser); await statusPage(browser); await usbPage(browser); } finally { await browser.close(); }
})().catch(error=>{ console.error(error.message.slice(0,200)); process.exitCode=1; });
