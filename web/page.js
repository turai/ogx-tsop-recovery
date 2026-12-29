import {assemble, inspect, uf2} from "./rescue.js"; // build.py puts both into the page and drops this line

const $ = id => document.getElementById(id);
const facts = JSON.parse($("facts").textContent), data = JSON.parse($("data").textContent);
const picked = name => document.querySelector(`input[name=${name}]:checked`)?.value;
const CONSOLES = {"1.0": "Console 1.0", "1.1": "Consoles 1.1 to 1.3", "1.4": "Console 1.4"}, STOCK = {"1.0": "4034", "1.1": "4817", "1.4": "5713"};
const FOR = {"1.0": ["1.0"], "1.1": ["1.1", "1.4"], all: ["1.0", "1.1", "1.4"]}; // what the visitor can say of an unknown BIOS (facts.mcpx)
const slots = {"1.0": null, "1.1": null, "1.4": null}; // the BIOS for each kind of console; the same one more than once if it is for several
let unknown = []; // BIOSes the visitor has to tell the consoles of
let turn = Promise.resolve(); // one drop after the other

async function part(name) {
    const packed = Uint8Array.from(atob(data[name]), c => c.charCodeAt(0));
    return new Uint8Array(await new Response(new Blob([packed]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer());
}

// What goes into the dongle: one to three BIOSes. A known one goes before another one on the console (rescue.js, winners()), so an unknown one may cover more than its lines.
function images() {
    return [...new Set(Object.values(slots))].filter(bios => bios).map(bios => {
        const lines = Object.keys(slots).filter(line => slots[line] === bios);
        return {...bios, mcpx: bios.fits ?? (lines[0] !== "1.0" ? "1.1" : lines.length > 1 ? "all" : "1.0")};
    });
}

function fileName() {
    const names = images().map(({name}) => name.normalize("NFKD").replace(/[^A-Za-z0-9._-]+/g, "-").replace(/^-+|-+$/g, "") || "bios");
    return `${picked("action") === "write" ? "repair" : "check"}-${names.join("-and-")}-${$("board").value}.uf2`;
}

function element(kind, text, ...inside) {
    const made = document.createElement(kind);
    made.textContent = text;
    made.append(...inside);
    return made;
}

function row(line, bios) {
    const item = document.createElement("li"), text = document.createElement("div");
    text.append(element("small", CONSOLES[line]), element("b", bios?.name ?? "No BIOS yet"));
    text.append(element("small", !bios ? `The dongle will refuse this kind of console. The stock BIOS for it: ${STOCK[line]}.` : bios.known ? "Stock BIOS, undamaged."
        : "Not a stock BIOS that this page knows."));
    item.append(text);
    item.className = bios ? "ready" : "";
    if (bios) {
        const remove = element("button", "Remove");
        remove.type = "button";
        remove.setAttribute("aria-label", `Remove ${bios.name}`);
        remove.addEventListener("click", () => { // from all its lines
            for (const other in slots)
                if (slots[other] === bios)
                    slots[other] = null;
            $("message").replaceChildren();
            refresh();
        });
        item.append(remove);
    }
    return item;
}

function refresh() {
    const chosen = images(), ready = chosen.length && !unknown.length, write = picked("action") === "write";
    $("slots").hidden = !chosen.length;
    $("slots").replaceChildren(...Object.entries(slots).map(([line, bios]) => row(line, bios)));
    $("ask").hidden = !unknown.length;
    if (unknown.length)
        $("ask-title").textContent = `Which consoles is “${unknown[0].name}” made for?`;
    $("make").disabled = !ready;
    $("make").textContent = ready ? `Download ${fileName()}` : unknown.length ? "Say which consoles the BIOS is for" : "Choose a BIOS first";
    $("effect").textContent = !ready ? "" : write ? `The dongle will erase the BIOS chip of the console you put it on, and write ${chosen.length > 1 ? "the BIOS for that console" : "this BIOS"}. The TV says so first and waits 30 seconds.`
        : "The dongle will only look at the console’s BIOS chip. Nothing is erased or written.";
    $("done").hidden = true;
}

function say(kind, text) {
    const line = element("p", text);
    line.className = kind;
    $("message").append(line);
}

function put(bios, lines) {
    for (const line of lines)
        slots[line] = bios;
}

async function take(files) {
    $("message").replaceChildren();
    for (const file of files) {
        const found = file.size > 0x1000000 ? {error: "This file is far too large for a BIOS image."} : inspect(new Uint8Array(await file.arrayBuffer()), file.name, facts);
        if (found.error)
            say("bad", `${file.name}: ${found.error}`);
        else if (found.known) {
            const line = found.fits === "1.0" ? "1.0" : found.focus ? "1.4" : "1.1";
            if (slots[line]?.known && slots[line].known !== found.known)
                say("odd", `${found.known} takes the place of ${slots[line].known}: the dongle holds one BIOS for each kind of console.`);
            put(found, [line]);
        } else {
            if (found.odd)
                say("odd", `${file.name} does not begin like the BIOSes we have seen. Are you sure that it is one?`);
            unknown.push(found);
        }
    }
    refresh();
}

async function make() {
    const name = fileName(), board = $("board").value;
    const choices = {images: images(), write: picked("action") === "write"};
    $("make").disabled = true;
    try {
        const [start, rest, area] = await Promise.all([part(board), part("rest"), part("area")]);
        const firmware = new Uint8Array(start.length + rest.length);
        firmware.set(start);
        firmware.set(rest, start.length);
        const link = document.createElement("a");
        link.href = URL.createObjectURL(new Blob([uf2(assemble(firmware, area, facts, choices), facts)], {type: "application/octet-stream"}));
        link.download = name;
        link.click();
        setTimeout(() => URL.revokeObjectURL(link.href), 60000);
        $("done-name").textContent = name;
        $("done").hidden = false;
    } catch (error) {
        $("message").replaceChildren();
        say("bad", `The file could not be made: ${error.message}. A current version of Firefox, Chrome, Edge or Safari is needed.`);
    }
    $("make").disabled = false;
}

for (const [board, title] of Object.entries(facts.boards))
    $("board").append(new Option(title, board));
try { $("board").value = localStorage.getItem("board") ?? "rp2040_zero_tiny"; } catch {}
if (!$("board").value)
    $("board").selectedIndex = 0;
$("board").addEventListener("change", () => { try { localStorage.setItem("board", $("board").value); } catch {} });
document.addEventListener("change", event => event.target.id !== "file" && refresh());
const add = list => { const files = [...list]; turn = turn.then(() => take(files)); };
$("file").addEventListener("change", () => { add($("file").files); $("file").value = ""; });
for (const button of document.querySelectorAll("#ask button"))
    button.addEventListener("click", () => { put(unknown.shift(), FOR[button.dataset.for]); refresh(); });
$("make").addEventListener("click", make);
for (const type of ["dragover", "dragleave", "drop"]) // anywhere on the page: a miss must not make the browser open the file
    addEventListener(type, event => {
        event.preventDefault();
        $("drop").classList.toggle("over", type === "dragover");
        if (type === "drop" && event.dataTransfer.files.length)
            add(event.dataTransfer.files);
    });
refresh();
