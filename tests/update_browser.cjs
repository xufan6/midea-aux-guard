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
  try { await statusPage(browser); await usbPage(browser); } finally { await browser.close(); }
})().catch(error=>{ console.error(error.message.slice(0,200)); process.exitCode=1; });
