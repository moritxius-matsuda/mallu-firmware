// mallu flasher: Quansheng UV-K5 bootloader over Web Serial.
// Same protocol as tools/k5flash.py: 38400 baud, packets AB CD <len> <payload+crc XOR key> DC BA.

const MAX_SIZE = 0xEFFF;

const PKT_XOR = [0x16, 0x6C, 0x14, 0xE6, 0x2E, 0x91, 0x0D, 0x40, 0x21, 0x35, 0xD5, 0x40, 0x13, 0x03, 0xE9, 0x80];

const FW_XOR = [
	0x47, 0x22, 0xC0, 0x52, 0x5D, 0x57, 0x48, 0x94, 0xB1, 0x60, 0x60, 0xDB, 0x6F, 0xE3, 0x4C, 0x7C,
	0xD8, 0x4A, 0xD6, 0x8B, 0x30, 0xEC, 0x25, 0xE0, 0x4C, 0xD9, 0x00, 0x7F, 0xBF, 0xE3, 0x54, 0x05,
	0xE9, 0x3A, 0x97, 0x6B, 0xB0, 0x6E, 0x0C, 0xFB, 0xB1, 0x1A, 0xE2, 0xC9, 0xC1, 0x56, 0x47, 0xE9,
	0xBA, 0xF1, 0x42, 0xB6, 0x67, 0x5F, 0x0F, 0x96, 0xF7, 0xC9, 0x3C, 0x84, 0x1B, 0x26, 0xE1, 0x4E,
	0x3B, 0x6F, 0x66, 0xE6, 0xA0, 0x6A, 0xB0, 0xBF, 0xC6, 0xA5, 0x70, 0x3A, 0xBA, 0x18, 0x9E, 0x27,
	0x1A, 0x53, 0x5B, 0x71, 0xB1, 0x94, 0x1E, 0x18, 0xF2, 0xD6, 0x81, 0x02, 0x22, 0xFD, 0x5A, 0x28,
	0x91, 0xDB, 0xBA, 0x5D, 0x64, 0xC6, 0xFE, 0x86, 0x83, 0x9C, 0x50, 0x1C, 0x73, 0x03, 0x11, 0xD6,
	0xAF, 0x30, 0xF4, 0x2C, 0x77, 0xB2, 0x7D, 0xBB, 0x3F, 0x29, 0x28, 0x57, 0x22, 0xD6, 0x92, 0x8B];

export class K5Error extends Error {}

export function crc16(data) {	// CRC-16/XMODEM
	let crc = 0;
	for (const b of data) {
		crc ^= b << 8;
		for (let i = 0; i < 8; i++) crc = crc & 0x8000 ? ((crc << 1) ^ 0x1021) & 0xFFFF : (crc << 1) & 0xFFFF;
	}
	return crc;
}

const xor = (data, key) => data.map((b, i) => b ^ key[i % key.length]);
const le32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;

// firmware.packed.bin (from make or a release) or a plain .bin -> {fw, version, text}
export function loadFirmware(data) {
	let fw, version, kind;
	const n = data.length;
	if (n > 0x2012 && crc16(data.subarray(0, n - 2)) === (data[n - 2] | (data[n - 1] << 8))) {
		const plain = xor(data.slice(0, n - 2), FW_XOR);
		version = plain.slice(0x2000, 0x2010);
		fw = new Uint8Array(n - 2 - 16);
		fw.set(plain.subarray(0, 0x2000));
		fw.set(plain.subarray(0x2010), 0x2000);
		kind = "packed";
	} else {
		fw = data;
		version = new Uint8Array(16);
		version[0] = 0x2A;	// "*": any bootloader
		kind = "plain";
	}
	if (fw.length < 0x1000 || fw.length > MAX_SIZE) throw new K5Error(`the file is ${fw.length} bytes, a K5 firmware is 4 to 60 KB`);
	const sp = le32(fw, 0), reset = le32(fw, 4);
	if (sp < 0x20000000 || sp > 0x20004000 || !(reset & 1) || reset >= 0xF000) throw new K5Error("this is not a UV-K5 firmware (the vector table doesn't fit)");
	let text = "";
	for (const b of version) { if (!b) break; text += String.fromCharCode(b); }
	text = text.replace(/^\*/, "").trim();
	return { fw, version, text: `${kind}, ${fw.length} bytes${text ? ", version " + text : ""}` };
}

export const serialSupported = () => typeof navigator !== "undefined" && "serial" in navigator;

export class K5Flasher {
	constructor(port, { log = () => {}, progress = () => {} } = {}) {
		this.port = port;
		this.log = log;
		this.progress = progress;
		this.buf = [];
		this.reader = null;
		this.closed = false;
	}

	async open() {
		await this.port.open({ baudRate: 38400 });
		this.writer = this.port.writable.getWriter();
		this.reader = this.port.readable.getReader();
		this.pump = (async () => {
			try {
				for (;;) {
					const { value, done } = await this.reader.read();
					if (done) break;
					for (const b of value) this.buf.push(b);
				}
			} catch (e) { /* port closed */ }
		})();
	}

	async close() {
		this.closed = true;
		try { await this.reader?.cancel(); } catch (e) { /* gone */ }
		try { this.reader?.releaseLock(); } catch (e) { /* gone */ }
		try { this.writer?.releaseLock(); } catch (e) { /* gone */ }
		try { await this.port.close(); } catch (e) { /* gone */ }
	}

	async send(payload) {
		const c = crc16(payload);
		const body = xor(Uint8Array.from([...payload, c & 0xFF, c >> 8]), PKT_XOR);
		const pkt = new Uint8Array(body.length + 6);
		pkt.set([0xAB, 0xCD, payload.length & 0xFF, payload.length >> 8]);
		pkt.set(body, 4);
		pkt.set([0xDC, 0xBA], body.length + 4);
		await this.writer.write(pkt);
	}

	packet() {
		const b = this.buf;
		for (;;) {
			let i = -1;
			for (let j = 0; j + 1 < b.length; j++) if (b[j] === 0xAB && b[j + 1] === 0xCD) { i = j; break; }
			if (i < 0) { b.splice(0, Math.max(0, b.length - 1)); return null; }
			b.splice(0, i);
			if (b.length < 4) return null;
			const n = b[2] | (b[3] << 8);
			if (n > 512) { b.splice(0, 2); continue; }
			if (b.length < n + 8) return null;
			if (b[n + 6] !== 0xDC || b[n + 7] !== 0xBA) { b.splice(0, 2); continue; }
			const pkt = xor(Uint8Array.from(b.slice(4, n + 6)), PKT_XOR).subarray(0, n);
			b.splice(0, n + 8);
			return pkt;
		}
	}

	// the next packet of this kind (0x18 bootloader info, 0x1A write answer), or null after timeoutMs
	async read(kind, timeoutMs) {
		const end = Date.now() + timeoutMs;
		while (Date.now() < end) {
			if (this.closed) throw new K5Error("cancelled");
			const p = this.packet();
			if (p) { if (p[0] === kind) return p; continue; }
			await new Promise((r) => setTimeout(r, 10));
		}
		return null;
	}

	async flash({ fw, version }, waitMs = 60000) {
		this.progress(0, "Waiting for the radio in flash mode (off, hold PTT, switch on) ...");
		const info = await this.read(0x18, waitMs);
		if (!info) throw new K5Error("no radio in flash mode found: switch it off, hold PTT and switch it on");
		let bl = "";
		for (const b of info.subarray(0x14, 0x14 + 7)) { if (!b) break; bl += String.fromCharCode(b); }
		this.log(`bootloader ${bl}`);
		await this.send(Uint8Array.from([0x30, 0x05, version.length, 0x00, ...version]));
		if (!(await this.read(0x18, 2000))) throw new K5Error("the bootloader doesn't answer");
		if (version[0] !== 0x2A && bl.charCodeAt(0) !== version[0]) throw new K5Error(`this firmware doesn't fit bootloader ${bl}`);
		const final = (fw.length + 0xFF) & ~0xFF;
		for (let addr = 0; addr < fw.length; addr += 0x100) {
			const block = new Uint8Array(0x100);
			block.set(fw.subarray(addr, addr + 0x100));
			const cmd = Uint8Array.from([0x19, 0x05, 0x0C, 0x01, 0x8A, 0x8D, 0x9F, 0x1D,
				addr >> 8, addr & 0xFF, final >> 8, final & 0xFF, 0x01, 0x00, 0x00, 0x00, ...block]);
			const last = addr + 0x100 >= fw.length;
			let ok = false;
			for (let attempt = 0; attempt < 3 && !ok; attempt++) {
				try {
					await this.send(cmd);
					ok = !!(await this.read(0x1A, 1500));
				} catch (e) {
					if (last) { ok = true; break; }	// the radio restarts right after the last block
					throw e;
				}
			}
			if (!ok && !last) throw new K5Error(`the radio didn't take block 0x${addr.toString(16)}: try again`);
			this.progress((addr + 0x100) / final, `Writing 0x${(addr + 0x100).toString(16).padStart(4, "0")} of 0x${final.toString(16)}`);
		}
		this.progress(1, "Done. The radio restarts (if not, switch it off and on).");
		return bl;
	}
}
