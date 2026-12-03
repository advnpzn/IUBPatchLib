const fs = require('fs');
const readline = require('readline');
const [root, src, patchPath, target] = process.argv.slice(2);
global.BinFile = require(root + '/rom-patcher-js/modules/BinFile');
const rp = require(root + '/rom-patcher-js/RomPatcher');
const source = new BinFile(src);
const patch = new BinFile(patchPath);
const expected = fs.readFileSync(target);
readline.createInterface({input: process.stdin}).on('line', () => {
    try {
        const start = process.hrtime.bigint();
        patch.seek(0);
        source.seek(0);
        const parsed = rp.parsePatchFile(patch);
        const output = parsed.apply(source, true);
        const ns = process.hrtime.bigint() - start;
        console.log(expected.equals(output._u8array) ? ns.toString() : 'wrong');
    } catch (err) {
        console.log('reject');
    }
});
