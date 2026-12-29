// Turns a BIOS image into the dongle's file (UF2). The same as flasher/rescue.py --board; test.mjs compares the two byte by byte. No page in here: page.js.
// facts: what build.py took from rescue.py (offsets, known images, ...).

export const SIZE = 0x40000;

export function crc32(data) {
    let crc = 0xFFFFFFFF;
    for (const byte of data) {
        crc ^= byte;
        for (let i = 0; i < 8; i++)
            crc = crc >>> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    return ~crc >>> 0;
}

// Not crypto.subtle: that is missing when the page comes over plain http.
export function sha256(data) {
    const primes = [], first = [], k = [];
    for (let n = 2; primes.length < 64; n++)
        if (primes.every(p => n % p))
            primes.push(n);
    const fraction = x => (x - Math.floor(x)) * 0x100000000 | 0;
    for (const p of primes) {
        if (first.length < 8)
            first.push(fraction(Math.sqrt(p)));
        k.push(fraction(Math.cbrt(p)));
    }
    const h = Int32Array.from(first), w = new Int32Array(64), blocks = Math.ceil((data.length + 9) / 64);
    const text = new Uint8Array(blocks * 64), view = new DataView(text.buffer);
    text.set(data);
    text[data.length] = 0x80;
    view.setUint32(text.length - 4, data.length * 8);
    const turn = (x, n) => x >>> n | x << 32 - n;
    for (let at = 0; at < text.length; at += 64) {
        for (let i = 0; i < 64; i++)
            w[i] = i < 16 ? view.getInt32(at + i * 4) : w[i - 16] + w[i - 7] + (turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ w[i - 15] >>> 3) +
                (turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ w[i - 2] >>> 10);
        let [a, b, c, d, e, f, g, j] = h;
        for (let i = 0; i < 64; i++) {
            const t = j + (turn(e, 6) ^ turn(e, 11) ^ turn(e, 25)) + (e & f ^ ~e & g) + k[i] + w[i] | 0;
            const u = (turn(a, 2) ^ turn(a, 13) ^ turn(a, 22)) + (a & b ^ a & c ^ b & c) | 0;
            j = g, g = f, f = e, e = d + t | 0, d = c, c = b, b = a, a = t + u | 0;
        }
        [a, b, c, d, e, f, g, j].forEach((x, i) => h[i] = h[i] + x | 0);
    }
    return Array.from(h, x => (x >>> 0).toString(16).padStart(8, "0")).join("");
}

const same = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);

// What was dropped: {error} or {image, name, known, fits, odd, focus}. focus: known to work with the 1.4's video encoder. fits: "1.0" or "1.1" for a known image. odd: it does not begin like a BIOS.
export function inspect(data, fileName, facts) {
    if (data.length !== SIZE && data.length !== 4 * SIZE)
        return {error: data.length === 2 * SIZE ? "This BIOS is 512 KB. The dongle writes BIOSes of 256 KB, because the later consoles' chips hold no more."
            : `This file has ${data.length.toLocaleString("en")} bytes. A BIOS image has exactly 262,144 bytes (256 KB), or 1,048,576 (1 MB) when it is the same 256 KB four times.`};
    const image = data.slice(0, SIZE);
    for (let at = SIZE; at < data.length; at += SIZE)
        if (!same(image, data.subarray(at, at + SIZE)))
            return {error: "This 1 MB file holds more than one BIOS. The dongle writes one BIOS of 256 KB: use the file of just that one."};
    if (image.every(byte => byte === image[0]))
        return {error: "This file is empty: every byte in it is the same."};
    if (!(image[0] & 1))
        return {error: "This is not a BIOS that can start from the console's own chip. (Bit 0 of its first byte has to be 1.)"};
    const [known, fits] = facts.known[sha256(image).slice(0, 8)] ?? [null, null];
    if (fits === "1.6")
        return {error: `This is ${known}, the BIOS of the 1.6 and 1.6b. These consoles have no chip that can be written, and the others show no picture with it.`};
    return {image, name: known ?? fileName.replace(/^.*[\\/]/, "").replace(/(.)\.[^.]*$/, "$1"), known, fits, odd: !same(image.subarray(0, 8), Uint8Array.from(facts.start)),
        focus: !!known && image[facts.encoder] >= 0x80};
}

// Which of these BIOSes the dongle takes on a 1.0, on a 1.1 to 1.3 and on a 1.4: as winners() in rescue.py.
export function winners(images, facts) {
    const fits = ({image, mcpx, known}, console) => (mcpx === "all" || mcpx === (console ? "1.1" : "1.0")) && (!known || !console || image[facts.encoder] < 0x80 === (console === 1));
    return [0, 1, 2].map(console => images.find(i => i.known && fits(i, console)) ?? images.find(i => !i.known && fits(i, console)));
}

// The dongle's flash from its start: the board's firmware with the program for the TV (1 MB), then the rescue area. area: rescue.py's, for a check only and with no
// image. images: one to three of {image, name, known, mcpx}, for different consoles. write: it ERASES AND WRITES the console's chip.
export function assemble(firmware, area, facts, {images, write}) {
    if (!images.length || images.length > facts.images.length || images.some(({image, mcpx}) => image.length !== SIZE || !(mcpx in facts.mcpx)) ||
        images.some(i => !winners(images, facts).includes(i)))
        throw new Error("bad image or console");
    const flash = new Uint8Array(firmware.length + area.length + (images.length - 1) * SIZE), ours = flash.subarray(firmware.length);
    const view = new DataView(flash.buffer, firmware.length);
    flash.set(firmware);
    ours.set(area);
    view.setUint32(facts.at.action, write ? facts.action.write : facts.action.check, true);
    images.forEach(({image, name, known, mcpx}, n) => {
        const move = facts.headers[n] - facts.header, set = (at, value) => view.setUint32(at + move, value, true);
        if (n)
            ours.set(area.subarray(facts.header, facts.header + 0x100), facts.headers[n]);
        ours.set(image, facts.images[n]);
        set(facts.at.confirm, write ? facts.confirm : 0);
        set(facts.at.crc, crc32(image));
        set(facts.at.mcpxForFlasher, facts.mcpx[mcpx]);
        set(facts.at.options, !known ? facts.option.notKnown : image[facts.encoder] < 0x80 ? facts.option.noFocus : 0);
        set(facts.at.mcpx, facts.mcpx[mcpx]);
        const letters = [...name].slice(0, 31).map(c => c.codePointAt(0) < 256 ? c.codePointAt(0) : 63); // Latin-1, else ?
        ours.fill(0, facts.at.name + move, facts.at.name + move + 32);
        ours.set(letters, facts.at.name + move);
    });
    return flash;
}

export function uf2(flash, facts) {
    const count = flash.length / 256, out = new Uint8Array(count * 512), view = new DataView(out.buffer);
    for (let i = 0; i < count; i++) {
        [0x0A324655, 0x9E5D5157, 0x2000, facts.base + i * 256, 256, i, count, facts.family].forEach((x, n) => view.setUint32(i * 512 + n * 4, x, true));
        out.set(flash.subarray(i * 256, i * 256 + 256), i * 512 + 32);
        view.setUint32(i * 512 + 508, 0x0AB16F30, true);
    }
    return out;
}
