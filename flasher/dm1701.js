// mallu flasher: Baofeng DM-1701 over WebUSB (the radio's DFU bootloader).
// The bootloader protocol, the stock file decoding and the flash plan are RadioFoundry's modules (vendor/radiofoundry,
// MIT). This file only puts them together for one radio and one image.

import { Dfu, WebUsbTransport, checkKey, usbSupported } from "./vendor/radiofoundry/dfu.js";
import { makePlan, KEEP, MERGE } from "./vendor/radiofoundry/plan.js";
import { forDevBuild, segments } from "./vendor/radiofoundry/manifest.js";
import * as stockfw from "./vendor/radiofoundry/stockfw.js";
import { sha256, toHex, fromHex } from "./vendor/radiofoundry/bytes.js";

export { usbSupported };
export const BOARD = "dm1701";
const KEY_STORE = "mallu-dm1701-key";

let data = null;
export async function boardData() {
	if (!data) data = await (await fetch(new URL("data/flash-boards.json", import.meta.url))).json();
	return data;
}

// The bootloader key saved in this browser after an earlier install, or null
export async function savedKey() {
	const fb = await boardData();
	try {
		const k = localStorage.getItem(KEY_STORE);
		return k ? await checkKey(fromHex(k), fb.boards[BOARD]) : null;
	} catch (e) {
		return null;
	}
}

// A Baofeng firmware file: {name, key, codec: {profile, segments}}. The key is derived from the file and checked
// against its known hash; the codec windows are decrypted and checked the same way. Nothing leaves the browser.
export async function openStock(file) {
	const fb = await boardData();
	const board = fb.boards[BOARD];
	const sha = await sha256(file);
	const prof = stockfw.profileFor(fb.profiles, sha, BOARD);
	if (!prof) {
		const names = Object.values(fb.profiles).filter((p) => p.board === BOARD && !p.file_radio).map((p) => p.name).join(", ");
		throw new Error(`this isn't a Baofeng DM-1701 firmware file we know. Use one of: ${names}`);
	}
	// an MD-9600 file holds the same codec but is encrypted for that radio: it gives no DM-1701 key
	const key = prof.file_radio ? await savedKey() : await checkKey(await stockfw.deriveKey(file, board.key_sha256, fb), board);
	if (!key) throw new Error(`${prof.name} gives the codec but not the DM-1701 bootloader key. Use a DM-1701 file once, or tick "keep its codec"`);
	const codec = await stockfw.extract(file, key, fb, fb.profiles, BOARD);
	try { localStorage.setItem(KEY_STORE, toHex(key)); } catch (e) { /* not remembered */ }
	return { name: prof.name, key, codec };
}

// The flash plan: with a stock file the codec is written too (needed when the radio comes from the original firmware
// or OpenGD77), without one the codec already in the radio stays (an update of a radio running mallu).
export async function plan(image, stock) {
	const fb = await boardData();
	const board = fb.boards[BOARD];
	const manifest = await forDevBuild(board, image);
	if (stock) {
		const prof = stock.codec.profile;
		return makePlan(board, segments(manifest, image), MERGE, stock.codec.segments, stockfw.layoutWindows(prof, fb), { vectorLast: true });
	}
	return makePlan(board, segments(manifest, image), KEEP);
}

export async function flash(thePlan, key, { log = () => {}, progress = () => {} } = {}) {
	const fb = await boardData();
	const transport = await WebUsbTransport.request(fb.boards[BOARD]);
	try {
		await new Dfu(transport, { log }).run(thePlan, key, (done, total) => progress(done / total, `Writing block ${done} of ${total}`));
	} finally {
		try { await transport.device.close(); } catch (e) { /* the radio restarted */ }
	}
}
