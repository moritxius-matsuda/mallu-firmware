// mallu flasher: the page. k5.js and dm1701.js do the work.
import { K5Flasher, loadFirmware, serialSupported } from "./k5.js";
import * as dm from "./dm1701.js";

const $ = (id) => document.getElementById(id);

// tabs
for (const b of document.querySelectorAll(".tab")) {
	b.addEventListener("click", () => {
		for (const o of document.querySelectorAll(".tab")) {
			o.setAttribute("aria-selected", String(o === b));
			$(o.dataset.tab).hidden = o !== b;
		}
	});
}
if (location.hash === "#dm1701") document.querySelector('[data-tab="dm"]').click();
if (!serialSupported() || !dm.usbSupported()) $("unsupported").hidden = false;

const readFile = (input) => new Promise((resolve, reject) => {
	const f = input.files?.[0];
	if (!f) return reject(new Error("choose a file first"));
	f.arrayBuffer().then((b) => resolve(new Uint8Array(b)), reject);
});

async function fetchBin(path) {
	const r = await fetch(path, { cache: "no-cache" });
	if (!r.ok) throw new Error(`${path} isn't on this site (${r.status})`);
	return new Uint8Array(await r.arrayBuffer());
}

function ui(prefix) {
	const sec = $(prefix === "k5" ? "k5" : "dm");
	const bar = sec.querySelector(".bar div");
	const status = $(prefix + "status"), log = $(prefix + "log");
	return {
		log: (s) => { log.textContent += s + "\n"; log.scrollTop = log.scrollHeight; },
		progress: (f, text) => { bar.style.width = `${Math.round(f * 100)}%`; if (text) status.textContent = text; },
		status: (text, kind = "") => { status.textContent = text; status.className = "status " + kind; },
		reset: () => { log.textContent = ""; bar.style.width = "0"; bar.parentElement.hidden = false; status.textContent = ""; status.className = "status"; },
	};
}

// release versions, written by the site workflow
fetch("firmware/versions.json", { cache: "no-cache" }).then((r) => r.ok ? r.json() : null).then((v) => {
	if (v?.k5) $("k5ver").textContent = v.k5;
	if (v?.dm1701) $("dmver").textContent = v.dm1701;
}).catch(() => {});

// UV-K5
$("k5go").addEventListener("click", async () => {
	const u = ui("k5");
	u.reset();
	const go = $("k5go");
	go.disabled = true;
	let fl = null;
	try {
		const src = document.querySelector('input[name="k5src"]:checked').value;
		const data = src === "file" ? await readFile($("k5file")) : await fetchBin("firmware/firmware.packed.bin");
		const fw = loadFirmware(data);
		u.log("firmware: " + fw.text);
		const port = await navigator.serial.requestPort();
		fl = new K5Flasher(port, u);
		await fl.open();
		const bl = await fl.flash(fw);
		u.status(`Done (bootloader ${bl}). The radio restarts with the new firmware.`, "ok");
	} catch (e) {
		u.status(e.name === "NotFoundError" ? "No serial port chosen." : "Failed: " + e.message, "err");
	} finally {
		await fl?.close();
		go.disabled = false;
	}
});

// DM-1701
let stock = null;
$("dmstock").addEventListener("change", async () => {
	const note = $("dmstocknote");
	stock = null;
	note.textContent = "Checking the file ...";
	note.className = "note";
	try {
		stock = await dm.openStock(await readFile($("dmstock")));
		note.textContent = `OK: ${stock.name}. Key and codec found.`;
		note.className = "note ok";
	} catch (e) {
		note.textContent = e.message;
		note.className = "note err";
	}
});

$("dmgo").addEventListener("click", async () => {
	const u = ui("dm");
	u.reset();
	const go = $("dmgo");
	go.disabled = true;
	try {
		const keep = $("dmkeep").checked;
		let key = stock?.key || null;
		if (!stock) {
			if (!keep) throw new Error("choose Baofeng's firmware file first (step 2)");
			key = await dm.savedKey();
			if (!key) throw new Error("this browser has no saved key yet: choose Baofeng's firmware file once");
		}
		const src = document.querySelector('input[name="dmsrc"]:checked').value;
		const image = src === "file" ? await readFile($("dmfile")) : await fetchBin("firmware/mallu-dm1701.bin");
		const plan = await dm.plan(image, keep ? null : stock);
		u.log(`image ${image.length} bytes, ${keep ? "keeping the codec in the radio" : "writing the codec from " + stock.name}`);
		u.log(`${plan.erase.length} sectors to erase, ${plan.totalBlocks} blocks to write`);
		await dm.flash(plan, key, u);
		u.status("Done. The radio restarts into mallu.", "ok");
	} catch (e) {
		u.status(e.name === "NotFoundError" ? "No radio chosen. Is it in bootloader mode, and on Windows, has it the WinUSB driver?" : "Failed: " + e.message, "err");
	} finally {
		go.disabled = false;
	}
});
