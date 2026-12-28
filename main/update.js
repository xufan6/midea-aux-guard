// Shared by the local status page and the USB updater. ESP-IDF's first
// segment contains esp_app_desc_t at byte 32 in an S3 application image.
function hex(bytes) {
  return Array.from(bytes, b => b.toString(16).padStart(2, '0')).join('');
}

function application(bytes) {
  const data = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
  const field = offset => new TextDecoder().decode(bytes.subarray(offset, offset + 32)).split('\0')[0];
  if (bytes.length < 320 || bytes.length > 0x1e0000 || bytes[0] !== 0xe9 ||
      data.getUint16(12, true) !== 9 || bytes[23] !== 1 ||
      data.getUint32(32, true) !== 0xabcd5432 || field(80) !== 'midea_aux_guard' ||
      !/^\d+\.\d+\.\d+$/.test(field(48))) {
    throw Error('Choose the Midea Aux Guard ESP32-S3 application file ending in -ota.bin.');
  }
  return {version: field(48), build: hex(bytes.subarray(176, 184))};
}

function parseStatus(text) {
  return Object.fromEntries(text.trim().split(/\s+/).map(field => field.split('=')));
}

function canUpdate(state) {
  return state.ota === '1' && state.usb_ota === '1' && state.portal === '0' &&
    /^ota_[01]$/.test(state.slot) && /^[\da-f]{16}$/.test(state.board);
}

function verified(before, current, image) {
  return canUpdate(current) && current.board === before.board && current.version === image.version &&
    current.build === image.build && current.slot !== before.slot &&
    ['wifi', 'devices', 'pairs'].every(key => current[key] === before[key]);
}

function verifiedText(state) {
  return 'Verified after restart · v' + state.version + ' · ' + state.slot +
    ' · ' + state.wifi + ' Wi-Fi · ' + state.devices + ' ACs';
}

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
