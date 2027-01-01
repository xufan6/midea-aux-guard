// Exercise the real bundled installer with a fake serial port. All traffic stays local.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const crypto = require('node:crypto');
const {chromium} = require('playwright');
const base = 'http://localhost/midea-aux-guard/';
const mime = {js:'text/javascript',html:'text/html',json:'application/json'};
async function test(browser) {
  const page = await browser.newPage({locale:'en-US',viewport:{width:820,height:980}});
  const errors=[];
  page.on('pageerror', e=>errors.push(e.message));
  page.setDefaultTimeout(9000);
  await page.route('**/*', route=>{
    const url=route.request().url();
    if(!url.startsWith(base)) {errors.push(url);return route.abort();}
    const path=url.slice(base.length)||'index.html';
    if(!/^[\w./-]+$/.test(path)||path.includes('..')||!fs.existsSync('_site/'+path)){
      errors.push(path);return route.abort();
    }
    return route.fulfill({path:'_site/'+path,contentType:mime[path.split('.').pop()]||'application/octet-stream'});
  });
  await page.addInitScript(()=>{
    window.opens=0;
    Object.defineProperty(navigator,'serial',{value:{
      requestPort:async()=>({
        open:async()=>{ window.opens++; },close:async()=>{},getInfo:()=>({}),
      }),
    }});
  });
  await page.goto(base);
  assert.match(await page.innerText('aside'),/erases all flash/);
  assert.match(await page.textContent('details'),/esptool erase-flash/);
  const manifest=JSON.parse(fs.readFileSync('_site/firmware/manifest.json'));
  assert.equal(manifest.name,'Midea Aux Guard');
  assert.equal(manifest.new_install_improv_wait_time,0);
  assert.equal(manifest.new_install_prompt_erase,false);
  assert.equal(await page.locator('.meta a').textContent(),'v'+manifest.version);
  assert.equal(await page.locator('esp-web-install-button').getAttribute('manifest'),'./firmware/manifest.json');
  assert.deepEqual(manifest.builds.map(b=>b.chipFamily),['ESP32-C3','ESP32-S3']);
  for(const build of manifest.builds){
    const c3=build.chipFamily==='ESP32-C3';
    const name='aux-guard-'+(c3?'c3':'s3')+'-v'+manifest.version;
    assert.deepEqual(build.parts,[{path:name+'.factory.bin',offset:0}]);
    assert.equal(build.ota.path,name+'.ota.bin');
    for (const part of [build.parts[0],build.ota]) {
      const expected=fs.readFileSync('dist/firmware/'+part.path);
      assert.equal(expected.readUInt16LE(12),c3?5:9);
      if(part===build.ota)assert.equal(crypto.createHash('md5').update(expected).digest('hex'),part.md5);
      const hash=await page.evaluate(async path=>{
        const data=await (await fetch(new URL(path,new URL('./firmware/manifest.json',location.href)))).arrayBuffer();
        return [...new Uint8Array(await crypto.subtle.digest('SHA-256',data))].join(',');
      },part.path);
      assert.equal(hash,[...crypto.createHash('sha256').update(expected).digest()].join(','));
    }
  }
  for(const width of [320,820]){
    await page.setViewportSize({width,height:960});
    assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  }
  await page.click('button[slot=activate]');
  await page.getByText('Install Midea Aux Guard',{exact:true}).click();
  await page.getByText(/All data on the device will be erased/).waitFor();
  assert.equal(await page.evaluate(()=>window.opens),1);
  await page.addInitScript(()=>{
    Object.defineProperty(navigator,'languages',{value:['zh-CN','en-US']});
    Object.defineProperty(navigator,'language',{value:'zh-CN'});
  });
  await page.setViewportSize({width:320,height:740});
  await page.reload();
  assert.equal(await page.locator('html').getAttribute('lang'),'zh-CN');
  assert.match(await page.innerText('aside'),/擦除|清空/);
  assert.match(await page.innerText('button[slot=activate]'),/擦除|清空/);
  assert.equal(await page.locator('esp-web-install-button').getAttribute('manifest'),'./firmware/manifest.json');
  assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
  assert.equal(await page.evaluate(()=>window.opens),0);
  assert.deepEqual(errors,[]);
  console.log('PASS Web Serial chooser, factory erase confirmation, responsive layout and all four C3/S3 image hashes');
}
(async()=>{
  const browser=await chromium.launch(process.env.BROWSER_CHANNEL?{channel:process.env.BROWSER_CHANNEL}:{});
  try{await test(browser);}finally{await browser.close();}
})();
