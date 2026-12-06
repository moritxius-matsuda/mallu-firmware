// mallu flasher: the page. k5.js and dm1701.js do the work.
// start() wires up a page with the flasher's element ids (index.html here, or the page on mal.lu).
// Paths are relative to this file, so the page itself may live anywhere.
import { K5Flasher, loadFirmware, serialSupported } from "./k5.js";
import * as dm from "./dm1701.js";

const here = (path) => new URL(path, import.meta.url).href;

// German texts; English is the source text. Progress lines from k5.js and dm1701.js go through the patterns.
const DE = {
	"choose a file first": "zuerst eine Datei wählen",
	"No serial port chosen.": "Kein serieller Anschluss gewählt.",
	"Failed: ": "Fehlgeschlagen: ",
	"Checking the file ...": "Datei wird geprüft …",
	"Key and codec found.": "Schlüssel und Codec gefunden.",
	"choose Baofeng's firmware file first (step 2)": "zuerst die Baofeng-Firmwaredatei wählen (Schritt 2)",
	"this browser has no saved key yet: choose Baofeng's firmware file once": "dieser Browser hat noch keinen Schlüssel gespeichert: einmal die Baofeng-Firmwaredatei wählen",
	"Done. The radio restarts into mallu.": "Fertig. Das Funkgerät startet mit mallu neu.",
	"No radio chosen. Is it in bootloader mode, and on Windows, has it the WinUSB driver?": "Kein Funkgerät gewählt. Ist es im Bootloader-Modus, und hat es unter Windows den WinUSB-Treiber?",
};
const DE_PATTERNS = [
	[/^Done \(bootloader (.*)\)\. The radio restarts with the new firmware\.$/, "Fertig (Bootloader $1). Das Funkgerät startet mit der neuen Firmware."],
	[/^Waiting for the radio in flash mode \(off, hold PTT, switch on\) \.\.\.$/, "Warte auf das Funkgerät im Flash-Modus (aus, PTT halten, einschalten) …"],
	[/^Writing (0x[0-9a-f]+) of (0x[0-9a-f]+)$/, "Schreibe $1 von $2"],
	[/^Writing block (\d+) of (\d+)$/, "Schreibe Block $1 von $2"],
	[/^Done\. The radio restarts \(if not, switch it off and on\)\.$/, "Fertig. Das Funkgerät startet neu (sonst aus- und einschalten)."],
	[/^(.*) isn't on this site \((\d+)\)$/, "$1 gibt es auf dieser Seite nicht ($2)"],
];

export function start({ lang = document.documentElement.lang } = {}) {
	const de = String(lang).startsWith("de");
	const tr = (s) => {
		if (!de || !s) return s;
		if (DE[s]) return DE[s];
		for (const [re, out] of DE_PATTERNS) if (re.test(s)) return s.replace(re, out);
		return s;
	};
	const $ = (id) => document.getElementById(id);

	// tabs
	const tabs = document.querySelectorAll(".tab");
	for (const b of tabs) {
		b.addEventListener("click", () => {
			for (const o of tabs) {
				o.setAttribute("aria-selected", String(o === b));
				$(o.dataset.tab).hidden = o !== b;
			}
		});
	}
	if (location.hash === "#dm1701") document.querySelector('[data-tab="dm"]').click();
	if (!serialSupported() || !dm.usbSupported()) $("unsupported").hidden = false;

	const readFile = (input) => new Promise((resolve, reject) => {
		const f = input.files?.[0];
		if (!f) return reject(new Error(tr("choose a file first")));
		f.arrayBuffer().then((b) => resolve(new Uint8Array(b)), reject);
	});

	async function fetchBin(path) {
		const r = await fetch(here(path), { cache: "no-cache" });
		if (!r.ok) throw new Error(`${path} isn't on this site (${r.status})`);
		return new Uint8Array(await r.arrayBuffer());
	}

	function ui(prefix) {
		const sec = $(prefix === "k5" ? "k5" : "dm");
		const bar = sec.querySelector(".bar div");
		const status = $(prefix + "status"), log = $(prefix + "log");
		return {
			log: (s) => { log.textContent += s + "\n"; log.scrollTop = log.scrollHeight; },
			progress: (f, text) => { bar.style.width = `${Math.round(f * 100)}%`; if (text) status.textContent = tr(text); },
			status: (text, kind = "") => { status.textContent = text; status.className = "status " + kind; },
			reset: () => { log.textContent = ""; bar.style.width = "0"; bar.parentElement.hidden = false; status.textContent = ""; status.className = "status"; },
		};
	}
	const failed = (e) => tr("Failed: ") + tr(e.message);

	// versions of the firmware on this site
	fetch(here("firmware/versions.json"), { cache: "no-cache" }).then((r) => r.ok ? r.json() : null).then((v) => {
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
			u.status(tr(`Done (bootloader ${bl}). The radio restarts with the new firmware.`), "ok");
		} catch (e) {
			u.status(e.name === "NotFoundError" ? tr("No serial port chosen.") : failed(e), "err");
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
		note.textContent = tr("Checking the file ...");
		note.className = "note";
		try {
			stock = await dm.openStock(await readFile($("dmstock")));
			note.textContent = `OK: ${stock.name}. ${tr("Key and codec found.")}`;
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
			u.status(tr("Done. The radio restarts into mallu."), "ok");
		} catch (e) {
			u.status(e.name === "NotFoundError" ? tr("No radio chosen. Is it in bootloader mode, and on Windows, has it the WinUSB driver?") : failed(e), "err");
		} finally {
			go.disabled = false;
		}
	});
}
