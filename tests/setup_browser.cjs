// Optional offline browser test. Run tools/prepare_web.py first.
// All requests are intercepted. Never use a real account, clipboard or Wi-Fi.
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const source = file => fs.readFileSync(path.join(__dirname, '..', 'main', file), 'utf8');
const ap = 'http://192.168.4.1';
const lan = 'http://192.168.10.50';
const marker = 'a1'.repeat(16);
const policy = "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; " +
    "frame-ancestors 'none'; form-action 'none'; base-uri 'none'; connect-src 'self'";

async function check(browser, scenario, width) {
    const context = await browser.newContext({ viewport: { width, height: 800 }, serviceWorkers: 'block' });
    const popup = ['copy', 'manual', 'closed'].includes(scenario);
    const errors = [];
    let session = '', leaves = 0, probes = 0, scans = 0, sessionChecks = 0;
    await context.addInitScript(fail => {
        document.execCommand = command => command === 'copy' && !fail;
    }, scenario === 'manual');
    await context.route('**/*', async route => {
        const req = route.request();
        const headers = req.headers();
        const url = req.url();
        const text = (body, extra = {}) => route.fulfill({ body, contentType: 'text/plain', headers: extra });
        const html = (file, csp) => route.fulfill({
            body: source(file), contentType: 'text/html; charset=utf-8',
            headers: { 'Content-Security-Policy': csp, 'Referrer-Policy': 'no-referrer' }
        });
        if (url === ap + '/' || url === ap + '/setup')
            return html('join.html', policy + ' http://*:80/setup-ready');
        if (url === ap + '/status') return text('wifi=0 ota=0');
        if (url === ap + '/networks') {
            scans++;
            if (scenario === 'retry' && scans === 1) return text('');
            return text('-62 0 ' + Buffer.from('Test Wi-Fi').toString('hex') + '\n');
        }
        if (url === ap + '/join' && req.method() === 'POST') {
            session = headers['x-setup'];
            if (!/^[a-f0-9]{32}$/.test(session) || session === marker) errors.push('Invalid session');
            return text('OK 192.168.10.50 ' + marker);
        }
        if (url === ap + '/leave' && headers['x-setup'] === session) {
            leaves++;
            return text('OK');
        }
        if (url === lan + '/setup-ready') {
            probes++;
            if (req.method() !== 'GET' || req.postData() || headers.cookie || headers.referer ||
                headers['x-setup'] || headers.origin !== ap || leaves !== 1) errors.push('Unexpected probe');
            if (scenario === 'slow' && probes < 3) return route.abort();
            const origin = scenario === 'blocked' ? 'https://example.invalid' : ap;
            return text(scenario === 'wrong' ? 'b2'.repeat(16) : marker, { 'Access-Control-Allow-Origin': origin });
        }
        if (url === lan + '/') return html('enroll.html', policy);
        if (url === lan + '/session' && req.method() === 'POST' && headers['x-setup'] === 'lan') {
            sessionChecks++;
            return text('OK');
        }
        errors.push('Unexpected request');
        return route.abort();
    });
    async function openTab() {
        const tab = await context.newPage();
        tab.setDefaultTimeout(11500);
        tab.on('pageerror', err => errors.push(err.name));
        return tab;
    }
    let page = await openTab();
    await page.goto(ap + (popup ? '/setup' : '/'));
    await page.getByText('1 network found.', { exact: false }).waitFor();
    assert.equal(scans, scenario === 'retry' ? 2 : 1);
    assert(await page.locator('#first').isVisible());
    assert.equal(await page.inputValue('#networks'), '1');
    if (scenario === 'retry') {
        await page.setViewportSize({width: 320, height: 265});
        await page.fill('#pass','bad');
        await page.click('#join');
        await page.waitForTimeout(300);
        assert(await page.evaluate(() => {
            const msg = document.querySelector('#msg');
            const rect = msg.getBoundingClientRect();
            return !!msg.textContent && msg.nextElementSibling.id === 'join' && rect.top >= 0 && rect.bottom <= innerHeight;
        }));
    }
    await page.fill('#pass', 'test-only');
    await page.click('#join');
    if (popup) {
        await page.locator('#copy').waitFor();
        const backup = await page.locator('#go').getAttribute('href');
        assert.equal(backup, lan + '/');
        assert.equal(leaves, 0);
        const closed = scenario === 'closed' && page.waitForResponse(ap + '/leave');
        if (scenario !== 'closed') {
            await page.click('#copy');
            assert.equal(leaves, 0);
            const copied = await page.textContent('#copied');
            assert(copied.includes(scenario === 'manual' ? 'hold' : 'copied'));
        }
        await page.click('#leave');
        if (scenario === 'closed') {
            await closed;
            await page.close();
            page = await openTab();
            await page.goto(backup);
        }
    }
    if (scenario === 'wrong') {
        await page.getByText('did not match', { exact: false }).waitFor();
        assert.equal(sessionChecks, 0);
        assert(await page.locator('#go').isHidden());
    } else {
        if (scenario === 'blocked') {
            await page.locator('#go').waitFor();
            assert.equal(sessionChecks, 0);
            await page.click('#go');
        }
        await page.locator('#account').waitFor();
        assert.equal(sessionChecks, 1);
        assert.equal(page.url(), lan + '/');
        assert(await page.locator('#account-help').isVisible());
        assert(await page.locator('#password-help').isVisible());
        assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    }
    assert.deepEqual(errors, []);
    assert.equal(leaves, 1);
    if (scenario !== 'closed') assert(probes >= (scenario === 'slow' ? 3 : 1));
    await context.close();
    console.log('PASS', scenario, width);
}

async function enrollment(browser, scenario, width) {
    const page = await browser.newPage({ viewport: { width, height: 820 }, serviceWorkers: 'block' });
    page.setDefaultTimeout(7500);
    const errors = [];
    page.on('pageerror', err => errors.push(err.name));
    const code = 'cd'.repeat(16);
    const update = 'AG1-' + Buffer.alloc(64, 42).toString('base64url');
    const initial = scenario.startsWith('code-');
    if (initial) await page.addInitScript(ok => {
        document.execCommand = command => command === 'copy' && ok;
    }, scenario === 'code-copy');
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
            return text('version=0.0.0 setup_step=0 portal=0 devices=3 online=1 wifi=1 ota=0 ip=192.168.10.50 ' +
                'chip_temp_c=42.3 wifi_rssi_dbm=-64 uptime_s=80 aux_off=5 cpu_min_mhz=40 cpu_max_mhz=80 ' +
                'auto_light_sleep=1 heap_internal_free_bytes=96000 poll_s=30 ac1=TEST0001,0011,online ' +
                'ac1_name=Bedroom ac1_room=Bedroom ac2=TEST0002,' + suffix + ',offline ac2_name=Desk%20AC ' +
                'ac2_room=Study ac3=TEST0003,0033,pending ac3_name=%E5%AE%A2%E5%8E%85');
        }
        if (req.headers()['x-setup'] === 'lan' && req.method() === 'POST') {
            if (url === lan + '/session') return scenario === 'expired-session' ? text('Closed',403) : text('OK');
            if (url === lan + '/cancel') return text('OK');
            if (url === lan + '/cloud/identify') {
                if (scenario === 'limit') return text('Setup limit reached', 429);
                if (scenario === 'login') return text('{"code":1234}');
                return text('{"code":0,"data":{"loginId":"test"}}');
            }
            if (url === lan + '/cloud/login')
                return text('{"code":0,"data":{"mdata":{"accessToken":"example"}}}');
            if (url === lan + '/cloud/appliances')
                return text(JSON.stringify({code: 0, data: {homeList: [{homegroupId: 1, roomList: rooms}]}}));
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
                return text('OK ' + (scenario === 'offline' ? 0 : 1) + ' ' + code);
            }
            if (url === lan + '/commit' && req.postData() === code) {
                commits++;
                if (scenario === 'storage') return text('STORAGE');
                if (initial) return text('OK ' + (scenario === 'code-usb' ? 'USB' : update));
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
        await page.getByText(scenario === 'login' ? 'code 1234' : 'request limit', { exact: false }).waitFor();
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
        await page.locator('#test').waitFor();
        assert.equal(await page.locator('.identity').first().innerText(), 'Bedroom\n110000000000011');
        assert((await page.locator('.identity').nth(1).innerText()).includes('Study · Desk AC'));
        await fits();
        await page.click('#test');
        if (scenario === 'full' || scenario === 'late-review') {
            await page.getByText(scenario === 'full' ? 'eight ACs in total' : 'Setup expired', { exact: false }).waitFor();
            assert.equal(commits, 0);
        } else {
            await page.locator('#review').waitFor();
            await fits();
            assert.equal(await page.locator('#readings .row').count(), 3);
            assert(await page.locator('#offline-note').isVisible());
            assert(await page.locator('#missing-note').isVisible());
            await page.click('#save');
            if (scenario === 'expired') {
                await page.getByText('Read AC status again', { exact: true }).click();
                await page.getByText('Save and restart', { exact: true }).click();
                assert.equal(checks, 2);
            }
            if (scenario === 'storage') {
                await page.getByText('verify the settings in flash', { exact: false }).waitFor();
                assert(await page.locator('#done').isHidden());
                assert.equal(reads, 0);
            } else {
                await page.getByText('Settings saved').waitFor();
                if (initial) {
                    await page.locator('#update').waitFor();
                    await fits();
                    assert.equal(await page.inputValue('#otaCode'), scenario === 'code-usb' ? '' : update);
                    if (scenario !== 'code-usb') {
                        await page.click('#copyCode');
                        assert((await page.innerText('#copyResult')).includes(
                            scenario === 'code-copy' ? 'Copied' : 'manually'));
                    }
                    if (scenario === 'code-copy') {
                        await page.getByText('back online', {exact:false}).waitFor();
                        assert(await page.locator('#update').isVisible());
                    }
                    await page.click('#skipCode');
                } else assert(await page.locator('#update').isHidden());
                await page.locator('#live').waitFor();
                assert(!(await page.content()).includes(update));
                assert(reads >= 2);
                assert.equal(page.url(), lan + '/');
                assert.equal(await page.locator('#units .row').first().locator('span').first().textContent(),'Bedroom');
                assert((await page.textContent('#units')).includes('Study · Desk AC'));
                assert((await page.textContent('#units')).includes('客厅'));
                assert.equal(await page.textContent('#online'), '1 / 3');
                assert((await page.textContent('#board')).includes('aux heat'));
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

async function phone(browser) {
    const page = await browser.newPage({viewport:{width:320,height:260},serviceWorkers:'block'});
    page.setDefaultTimeout(4500);
    let scans = 0, joins = 0;
    await page.route('**/*', route => {
        const req = route.request();
        const response = body => route.fulfill({body, contentType:'text/plain'});
        if (req.url() === ap + '/') return route.fulfill({body:source('join.html'),contentType:'text/html; charset=utf-8'});
        if (req.url() === ap + '/status') return response('wifi=0 ota=0');
        if (req.url() === ap + '/networks') {
            const row = (signal,name) => signal + ' 0 ' + Buffer.from(name).toString('hex') + '\n';
            scans++;
            return response(row(-50, 'First') + row(scans === 2 ? -33 : -70, 'Second'));
        }
        if (req.url() === ap + '/join') {
            joins++;
            return response('FAILED');
        }
        return route.abort();
    });
    const selected = () => page.locator('#networks option:checked').getAttribute('data-ssid');
    async function rescan() {
        await page.click('#scan');
        await page.waitForFunction(() => !document.querySelector('#scan').disabled);
    }
    await page.goto(ap + '/');
    await page.getByText('Strongest selected.',{exact:false}).waitFor();
    assert.equal(await selected(),'First');
    await rescan();
    assert.equal(await selected(),'Second');
    await page.fill('#pass','incorrect');
    await rescan();
    assert.equal(await selected(),'Second');
    await page.click('#join');
    await page.getByText('Could not connect.',{exact:false}).waitFor();
    await page.waitForTimeout(300);
    assert.equal(joins,1);
    assert(await page.evaluate(() => {
        const message = document.querySelector('#msg');
        const rect = message.getBoundingClientRect();
        return message.nextElementSibling.id === 'join' && rect.top >= 0 && rect.bottom <= innerHeight &&
            document.querySelector('#pass').getAttribute('aria-invalid') === 'true';
    }));
    await page.selectOption('#networks','1');
    assert.equal(await page.inputValue('#pass'),'');
    assert(await page.locator('#msg').isHidden());
    await page.close();
    console.log('PASS strongest network, rescan and rejected Wi-Fi password');
}

(async () => {
    const browser = await chromium.launch(process.env.BROWSER_CHANNEL ? { channel: process.env.BROWSER_CHANNEL } : {});
    try {
        await phone(browser);
        for (const group of [[['slow', 320], ['copy', 390], ['manual', 800]],
                             [['closed', 360], ['wrong', 375], ['retry', 1280], ['blocked', 412]]])
            await Promise.all(group.map(args => check(browser, ...args)));
        for (const group of [[['login', 320], ['limit', 390], ['cancel', 375], ['expired-session', 320]],
                             [['expired', 320], ['storage', 375], ['offline', 1120], ['full', 390]],
                             [['same-suffix', 375], ['late-review', 390]],
                             [['code-copy', 320], ['code-manual', 390], ['code-usb', 380]]])
            await Promise.all(group.map(args => enrollment(browser, ...args)));
    } finally {
        await browser.close();
    }
})().catch(err => {
    console.error(err.name, err.message.slice(0, 180));
    process.exitCode = 1;
});
