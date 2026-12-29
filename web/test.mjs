// Compares rescue.js with flasher/rescue.py: the same choices have to give the same file, byte by byte. After build.py. Needs python3; images: BIOS files to use too.
//   node web/test.mjs [IMAGE...]
import {execFileSync} from "node:child_process";
import {createHash} from "node:crypto";
import {mkdtempSync, readFileSync, rmSync, writeFileSync} from "node:fs";
import {tmpdir} from "node:os";
import {basename, join} from "node:path";
import {gunzipSync} from "node:zlib";
import {SIZE, assemble, crc32, inspect, sha256, uf2, winners} from "./rescue.js";

const root = join(import.meta.dirname, ".."), {facts, data} = JSON.parse(readFileSync(join(root, "out/web/test.json")));
const part = name => new Uint8Array(gunzipSync(Buffer.from(data[name], "base64")));
const check = (good, what) => { if (!good) { console.log("FAILED: " + what); process.exit(1); } };
const dir = mkdtempSync(join(tmpdir(), "rescue-web-"));

for (const length of [0, 3, 55, 56, 64, 1000]) {
    const bytes = Uint8Array.from({length}, (_, i) => i * 7);
    check(sha256(bytes) === createHash("sha256").update(bytes).digest("hex"), `sha256 of ${length} bytes`);
}
check(crc32(new TextEncoder().encode("123456789")) === 0xCBF43926, "crc32");

let seed = 1;
const made = Uint8Array.from({length: SIZE}, () => (seed = seed * 1103515245 + 12345 >>> 0) >>> 16);
made.set(facts.start);
const four = image => { const out = new Uint8Array(4 * SIZE); for (let i = 0; i < 4; i++) out.set(image, i * SIZE); return out; };
const refused = (bytes, what) => check(inspect(bytes, "x.bin", facts).error, "not refused: " + what);
refused(new Uint8Array(0), "empty file");
refused(made.slice(1), "a byte short");
refused(new Uint8Array(2 * SIZE), "512 KB");
refused(new Uint8Array(SIZE).fill(0xFF), "all FF");
refused(Uint8Array.from(made, (b, i) => i ? b : b & 0xFE), "bit 0 clear");
refused(four(made).fill(0, 3 * SIZE), "1 MB with two BIOSes");
check(!inspect(made, "a.bin", facts).odd && inspect(Uint8Array.from(made, (b, i) => i === 5 ? b ^ 1 : b), "a.bin", facts).odd, "odd start");

const files = [["My mod BIOS v1.2 with a very long name.bin", made], ["Bäckup €.rom", four(made)], ["noextension", made], ...process.argv.slice(2).map(f => [basename(f), new Uint8Array(readFileSync(f))])];
let compared = 0;
for (const [name, bytes] of files) {
    const found = inspect(bytes, name, facts);
    if (found.error?.includes("of the 1.6"))
        continue;
    check(!found.error, `${name}: ${found.error}`);
    writeFileSync(join(dir, name), bytes);
    for (const board of Object.keys(facts.boards))
        for (const [write, mcpx] of [[true, found.fits ?? "all"], [false, found.fits ?? "1.0"], [true, found.fits ?? "1.1"]]) {
            const firmware = Uint8Array.from([...part(board), ...part("rest")]);
            const ours = uf2(assemble(firmware, part("area"), facts, {images: [{...found, mcpx}], write}), facts), out = join(dir, "out.uf2");
            execFileSync("python3", [join(root, "flasher/rescue.py"), join(dir, name), out, "--board", board, "--mcpx", mcpx, ...(write ? ["--erase-and-write"] : [])]);
            check(Buffer.compare(readFileSync(out), Buffer.from(ours)) === 0, `${name}, ${board}, ${mcpx}, write ${write}: not the same file`);
            compared++;
        }
}
// Two and three BIOSes in one file: every combination in which each is used on some console.
const usable = files.map(([name, bytes]) => ({name, ...inspect(bytes, name, facts), file: name})).filter(f => !f.error);
const board = "rp2040_zero_tiny", firmware = Uint8Array.from([...part(board), ...part("rest")]), out = join(dir, "out.uf2");
const run = list => execFileSync("python3", [join(root, "flasher/rescue.py"), join(dir, list[0].file), out, "--board", board, ...(list[0].fits ? [] : ["--mcpx", list[0].mcpx]),
    ...list.slice(1).flatMap(i => ["--and", join(dir, i.file)]), "--erase-and-write"], {stdio: ["ignore", "ignore", "pipe"]});
const compare = list => {
    run(list);
    check(Buffer.compare(readFileSync(out), Buffer.from(uf2(assemble(firmware, part("area"), facts, {images: list, write: true}), facts))) === 0, `${list.map(i => i.file).join(" and ")}: not the same file`);
    compared++;
};
const old = usable.map(f => ({...f, mcpx: f.fits ?? "1.0"})).filter(f => f.mcpx === "1.0"), later = usable.map(f => ({...f, mcpx: f.fits ?? "1.1"})).filter(f => f.mcpx === "1.1");
const known = later.filter(f => f.known), middle = known.filter(f => !f.focus), newest = known.filter(f => f.focus);
for (const a of old) {
    for (const b of later)
        compare([a, b]);
    for (const b of middle)
        for (const c of newest) {
            compare([a, b, c]);
            check(winners([a, b, c], facts).every((w, i) => w.file === [a, b, c][i].file), "the wrong BIOS for a console");
        }
}
if (middle.length && newest.length) {
    const other = {...usable[0], mcpx: "1.1"}; // known ones go first
    check(winners([other, newest[0]], facts).map(w => w?.file).join() === [undefined, other.file, newest[0].file].join(), "a known BIOS has to go first");
    let refusedBoth = 0;
    for (const list of [[middle[0], {...middle[0], file: usable[0].file, known: null, mcpx: "1.1"}, newest[0]]]) // nothing left for the second
        try { assemble(firmware, part("area"), facts, {images: list, write: true}); } catch { refusedBoth++; }
    check(refusedBoth === 1, "a BIOS that is never used was taken");
}
rmSync(dir, {recursive: true});
console.log(`web: ${compared} files, all as from rescue.py`);
