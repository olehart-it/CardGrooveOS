const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const [js, bin] = process.argv.slice(2);
const image = fs.readFileSync(bin);
assert.equal(image[0], 0xe9);
assert.equal(image.readUInt32LE(32), 0xabcd5432);
assert.notDeepEqual([...image.subarray(0x8000, 0x8003)], [0xaa, 0x50, 0x01]);
assert(image.length <= 0x4f0000);
const elements = Object.create(null);
const element = () => ({style: {}, appendChild() {}});
const get = id => elements[id] ??= element();
get('fileInput').files = [{name: 'CardGrooveOS-v0.3.1.bin'}];
const requests = [];
const ctx = {
  window: {addEventListener() {}, alert(message) {throw Error(message);}},
  document: {getElementById: get, createElement: element, addEventListener() {}},
  console, Blob, FileReader: class {
    readAsArrayBuffer() { this.result = Uint8Array.from(image).buffer; this.onload(); }
  },
  FormData: class extends Map { append(key, value) {this.set(key, value);} },
  XMLHttpRequest: class {
    upload = {addEventListener() {}};
    status = 200;
    responseText = 'OK';
    open(method, path) {this.method = method; this.path = path;}
    addEventListener() {}
    send(body) {requests.push([this.method, this.path, body]); this.onload?.();}
  },
};
vm.runInNewContext(fs.readFileSync(js, 'utf8') + '\nanalyzeFile();', ctx);
assert.equal(get('uploadApp').style.display, 'inline');
assert.equal(get('uploadSpiffs').style.display, 'none');
get('uploadApp').onclick();
assert.equal(requests.length, 2);
const [ota, file] = requests;
assert.deepEqual(ota.slice(0, 2), ['POST', '/OTA']);
assert.deepEqual([...ota[2]], [['command', 0], ['size', image.length]]);
assert.deepEqual(file.slice(0, 2), ['POST', '/OTAFILE']);
file[2].get('file1').arrayBuffer().then(buf => {
  assert.deepEqual(Buffer.from(buf), image);
  console.log('Launcher 2.6.5 WebUI: command 0, uploads identical full app, SPIFFS option hidden');
});
