// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 clectric.audio
// The host's side after fm1-base's tests/rfm1_test.mjs, Copyright (C) 2026 Charles Vestal
// vellomir as an .rfm1, driven as RemoteFM1 drives it: a note in sounds, a key's note goes out, clock and transport
// come in and do no harm, a saved setting is there again in a second instance, and the screen is the one shape.
//   node app/tests/remote_test.mjs FILE.rfm1
import { readFileSync } from "node:fs";

const mod = new WebAssembly.Module(readFileSync(process.argv[2]));
let fails = 0;
const ok = (c, what) => { console.log(`  ${c ? "ok  " : "FAIL"} ${what}`); if (!c) fails++; };
const OCT_UP = 13, SAVE = 7;                            // plat.h's order of the buttons

function start(image) {
    let mem, now = 0, due = 0;
    const wasi = { fd_write: (fd, iov, n, nw) => {
        const v = new DataView(mem.buffer);
        let t = 0;
        for (let i = 0; i < n; i++) t += v.getUint32(iov + 8 * i + 4, true);
        v.setUint32(nw, t, true);
        return 0;
    }, fd_read: () => 8, fd_close: () => 8, fd_seek: () => 8, clock_time_get: () => 0,
    proc_exit: (c) => { throw new Error(`proc_exit ${c}`); } };
    const x = new WebAssembly.Instance(mod, { wasi_snapshot_preview1: wasi }).exports;
    mem = x.memory;
    x._initialize?.();
    const u8 = () => new Uint8Array(mem.buffer), dv = () => new DataView(mem.buffer), L = (i) => x.rfm1_layout(i);
    const panel = dv().getUint32(x.rfm1_get(6) + L(30), true);
    if (image) {
        const p = x.rfm1_alloc(image.length);
        u8().set(image, p);
        x.rfm1_flash_stage(p, image.length);
        x.rfm1_free(p);
    } else x.rfm1_flash_stage(0, 0);
    const s = x.rfm1_alloc(32), audio = x.rfm1_alloc(512), out = x.rfm1_alloc(4);
    u8().set(new TextEncoder().encode("fm1core:staged\0"), s);
    x.rfm1_options(s, 0, 0, 1);
    x.rfm1_boot_options(-1, 0, -1);
    u8()[panel + L(16)] = 2;
    x.rfm1_init(0);
    const run = (n) => {                                // n ms; -> the loudest sample
        let peak = 0;
        for (let i = 0; i < n; i++, now++) {
            x.rfm1_tick(now);
            if (now % 15 === 0) x.rfm1_frame(); else x.rfm1_idle();
            for (; due <= now; due += 128000 / 44100) {
                x.rfm1_audio(audio, 128);
                for (const v of new Int16Array(mem.buffer, audio, 256)) peak = Math.max(peak, Math.abs(v));
            }
        }
        return peak;
    };
    const outs = () => { const r = []; while (x.rfm1_midi_out_take(out)) r.push(dv().getUint32(out, true)); return r; };
    const midi = (st, a = 0, b = 0) => x.rfm1_midi_in(((st >= 0xF8 ? 0xF : st >> 4) | st << 8 | a << 16 | b << 24) >>> 0);
    const press = (b) => {
        dv().setUint32(panel + L(2), 1 << u8()[panel + L(13) + b], true);
        run(60);
        dv().setUint32(panel + L(2), 0, true);
        run(60);
    };
    const key = (k) => {                                // -> the note it sends
        outs();
        u8()[panel + L(7) + k] = 100;
        dv().setUint32(panel + L(1), 1 << k, true);
        run(60);
        dv().setUint32(panel + L(1), 0, true);
        run(60);
        const on = outs().find((p) => (p >>> 8 & 0xF0) === 0x90 && p >>> 24);
        return on === undefined ? -1 : on >>> 16 & 0x7F;
    };
    const flash = () => { x.rfm1_flash_sync(); return u8().slice(x.rfm1_flash(), x.rfm1_flash() + 0x100000); };
    const lcd = () => new Uint16Array(mem.buffer, panel + L(11), 240 * 240);
    return { x, run, midi, press, key, flash, lcd };
}

function shape(lcd) {                                   // the lit pixels as one disc -> its middle, or null
    let x0 = 240, x1 = -1, y0 = 240, y1 = -1, n = 0;
    lcd.forEach((v, i) => {
        if (!v) return;
        const x = i % 240, y = i / 240 | 0;
        n++;
        x0 = Math.min(x0, x), x1 = Math.max(x1, x), y0 = Math.min(y0, y), y1 = Math.max(y1, y);
    });
    const w = x1 - x0 + 1, h = y1 - y0 + 1;
    return Math.abs(w - 60) <= 3 && Math.abs(h - 60) <= 3 && Math.abs(n - Math.PI * 900) < 150 ? [(x0 + x1) / 2, (y0 + y1) / 2] : null;
}

const a = start();
const quiet = a.run(500);
a.midi(0x90, 60, 100);
const loud = a.run(300);
a.midi(0x80, 60);
ok(loud > 300 && loud > 4 * quiet, `a note in sounds (peak ${loud}, ${quiet} before)`);
const note = a.key(7);
ok(note === 60, `a key's note goes out (${note})`);
a.midi(0xFA);
for (let i = 0; i < 48; i++) { a.midi(0xF8); a.run(20); }
a.midi(0xFC);
ok(a.x.rfm1_halted() === 0 && a.key(7) === 60, "start, two beats of clock and stop come in: still playing");
const p = shape(a.lcd());
a.run(1000);
const q = shape(a.lcd());
ok(p && q && Math.hypot(p[0] - q[0], p[1] - q[1]) > 30, "the screen is the one shape, moving");
a.press(OCT_UP);
a.press(SAVE);
ok(a.key(7) === 72, "the octave up");
const b = start(a.flash());
b.run(500);
ok(b.key(7) === 72, "saved, and there again in a second instance");
ok(start().key(7) === 60, "a fresh one starts from the defaults");
console.log(fails ? `${fails} FAILED` : "all ok");
process.exit(fails ? 1 : 0);
