// The running application writes the inactive slot. This path never invokes
// the ROM bootloader, erases flash or requests the board's OTA credentials.
const button = document.getElementById('usb');
const result = document.getElementById('progress');
const show = message => { result.textContent = message; };

async function withPort(port, task) {
  await port.open({baudRate:115200});
  const reader = port.readable.getReader();
  const writer = port.writable.getWriter();
  const decoder = new TextDecoder();
  let buffer = '';
  async function request(command, prefix, timeout = 10000) {
    let timer;
    const response = async () => {
      await writer.write(new TextEncoder().encode(command + '\n'));
      while (true) {
        let end;
        while ((end = buffer.indexOf('\n')) >= 0) {
          const line = buffer.slice(0, end).trim();
          buffer = buffer.slice(end + 1);
          if (line.startsWith('MIDEA_ERROR ')) throw Error('Board rejected the request. Check setup and retry.');
          if (line.startsWith(prefix)) return line.slice(prefix.length);
        }
        const {value, done} = await reader.read();
        if (done) throw Error('Port disconnected.');
        buffer = (buffer + decoder.decode(value, {stream:true})).slice(-4096);
      }
    };
    try {
      return await Promise.race([response(), new Promise((_, reject) => {
        timer = setTimeout(() => reject(Error('No reply. Check the S3 port and close serial monitors.')), timeout);
      })]);
    } finally { clearTimeout(timer); }
  }
  async function status() {
    const id = hex(crypto.getRandomValues(new Uint8Array(8)));
    const line = await request('STATUS ' + id, 'MIDEA_STATUS ' + id + ' ', 5500);
    return parseStatus(line);
  }
  try {
    await sleep(1200);
    return await task(status, request);
  } finally {
    await reader.cancel().catch(() => {});
    reader.releaseLock();
    writer.releaseLock();
    await port.close().catch(() => {});
  }
}

async function download() {
  const response = await fetch('./midea-aux-guard-s3-@TAG@-ota.bin', {redirect:'error'});
  if (!response.ok) throw Error('Download failed. Try again later.');
  const bytes = new Uint8Array(await response.arrayBuffer());
  const hash = new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  if (hex(hash) !== '@SHA256@') throw Error('Download verification failed. Reload and try again.');
  return bytes;
}

async function install(port) {
  show('Reading the controller…');
  const pending = await withPort(port, async (status, request) => {
    let before = await status();
    // USB can answer just before the running application passes its boot checks.
    for (let i = 0; i < 3 && before.usb_ota === '0' && before.setup === 'locked' &&
        before.portal === '0' && before.ota === '1'; ++i) {
      await sleep(500);
      before = await status();
    }
    if (!canUpdate(before) || before.setup !== 'locked')
      throw Error('Update unavailable. Use a configured Aux Guard S3 running in normal mode.');
    if (!confirm('Update v' + before.version + ' to @TAG@ and restart? Wi-Fi, ACs and the update code will be kept.'))
      return null;
    show('Downloading and verifying @TAG@…');
    const bytes = await download();
    const image = application(bytes);
    if ('v' + image.version !== '@TAG@') throw Error('Unexpected application version.');
    if (await request('FW_BEGIN ' + bytes.length, 'MIDEA_OK ') !== 'next 0')
      throw Error('Board not ready.');
    let last = 0;
    while (last < bytes.length) {
      const part = bytes.subarray(last, last + 3072);
      last += part.length;
      const ack = await request('FW_DATA ' + btoa(String.fromCharCode(...part)), 'MIDEA_OK ');
      if (ack !== (last === bytes.length ? 'reboot' : 'next ' + last))
        throw Error('Transfer not confirmed. Check board status.');
      show('Writing the other slot · ' + Math.floor(last * 100 / bytes.length) + '%');
    }
    return {before, image};
  });
  if (!pending) return show('Cancelled. No changes made.');
  show('Waiting for restart and verification…');
  for (let attempt = 0; attempt < 6; ++attempt) {
    await sleep(2200);
    try {
      const current = await withPort(port, status => status());
      if (verified(pending.before, current, pending.image)) return show(verifiedText(current));
      if (canUpdate(current)) break;
    } catch { /* The native USB port may disappear while the S3 reboots. */ }
  }
  show('Restart not verified. Check the version and slot on the local status page before retrying.');
}

if (!navigator.serial) {
  show('Use desktop Chrome or Edge on HTTPS or localhost.');
} else {
  button.disabled = false;
  button.onclick = async () => {
    button.disabled = true;
    try {
      const port = await navigator.serial.requestPort({filters:[{usbVendorId:0x303a,usbProductId:0x1001}]});
      await install(port);
    } catch (error) {
      show(error.name === 'NotFoundError' ? 'No port selected.' :
        error.name === 'Error' ? error.message : 'Could not complete the update. Check the USB port and board status.');
    } finally { button.disabled = false; }
  };
}
