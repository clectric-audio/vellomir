// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 clectric.audio
// The host's side after fm1-base's tests/rfm1_test.mjs, Copyright (C) 2026 Charles Vestal
// vellomir as an .rfm1, driven as RemoteFM1 drives it: notes in and out, clock and transport in, the panel's names and
// nothing else of its look, what is left there again in a second instance, PLACE all the way round, and one hue on the
// screen. And its card for RemoteFM1's directory, and a screen reader's words for the site.
//   node app/tests/remote_test.mjs FILE.rfm1
import { existsSync, readFileSync } from "node:fs";

const mod = new WebAssembly.Module(readFileSync(process.argv[2]));
let fails = 0;
const ok = (c, what) => { console.log(`  ${c ? "ok  " : "FAIL"} ${what}`); if (!c) fails++; };
const FX = 0, HOME = 6, PLAY = 10, OCT_UP = 13;          // plat.h's order of the buttons
const PLACE = 2;                                        // and of the knobs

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
    const skip = (n) => { now += n; };
    const outs = () => { const r = []; while (x.rfm1_midi_out_take(out)) r.push(dv().getUint32(out, true)); return r; };
    const midi = (st, a = 0, b = 0) => x.rfm1_midi_in(((st >= 0xF8 ? 0xF : st >> 4) | st << 8 | a << 16 | b << 24) >>> 0);
    const hold = (b) => { dv().setUint32(panel + L(2), b < 0 ? 0 : 1 << u8()[panel + L(13) + b], true); run(60); };
    const press = (b) => { hold(b); hold(-1); };
    const turn = (e, n) => dv().setInt32(panel + L(5) + 4 * u8()[panel + L(14) + e], n, true);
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
    const text = (p) => { let t = ""; for (; p && u8()[p]; p++) t += String.fromCharCode(u8()[p]); return t; };
    const names = (from, to) => Array.from({ length: to - from }, (_, i) => text(x.rfm1_label(from + i)));
    const fixed = Array.from({ length: 14 }, (_, i) => text(dv().getUint32(x.rfm1_get(6) + L(27) + 4 * i, true)));
    return { x, run, skip, midi, press, hold, turn, key, flash, lcd, outs, names, fixed };
}

const a = start();
a.run(4000);                                            // (the logo first, then the picture)
const quiet = a.run(500);
a.midi(0x90, 62, 100);
const loud = a.run(400);
a.midi(0x80, 62);
ok(loud > 300 && loud > 4 * quiet, `a note in sounds, with nothing playing (peak ${loud}, ${quiet} before)`);
const note = a.key(9);
ok(note === 62, `a key's note goes out (${note})`);

// (RemoteFM1Metadata.json has the same names: RemoteFM1 uses those in a file that it builds itself)
const file = (name) => readFileSync(new URL(`../../${name}`, import.meta.url));
const { card, labels, skin } = JSON.parse(file("RemoteFM1Metadata.json"));
const own = "skin skin.background skin.background.landscape".split(" ")
    .filter((part) => WebAssembly.Module.customSections(mod, `rfm1.${part}`).length);
ok(!skin && !own.length, `no skin: RemoteFM1 shows its own orange FM-1 (${own.join(", ") || "none"})`);
const names = [..."SELECT ALGO PRESETS K1 K2 K3 K4 MASTER".split(" ").map((k) => labels.knobs[k]),
    ..."FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+".split(" ").map((k) => labels.buttons[k])];
const fixed = names.join(" ");
const panel = a.names(0, 22).join(" ");
ok(a.x.rfm1_labels_epoch() === 1 && panel === fixed, `the panel's names (${panel})`);
ok(a.fixed.join(" ") === names.slice(8).join(" "), "the buttons' names for a host that asks for no live ones");
ok(a.names(0, 49).every((t) => t.length <= 10), "ten characters at most");
a.hold(FX);
ok(a.x.rfm1_labels_epoch() !== 1 && a.names(3, 4)[0] === "LEVEL", "a layer held: the first knob is its level");
a.hold(HOME);
ok(a.names(22, 25).join(" ") === "F G A" && a.names(38, 40).join(" ") === "F# AB", "HOME held: the keys are the roots");
a.hold(-1);
ok(a.x.rfm1_labels_epoch() === 1 && a.names(22, 49).every((t) => !t), "let go: as before");

// a computer's clock at 100 beats a minute for 16 beats, then its stop
const played = [];
const listen = (n) => { a.run(n); played.push(...a.outs()); };
a.outs();
a.midi(0xFA);
for (let i = 0; i < 16 * 24; i++) { a.midi(0xF8); listen(25); }
const kinds = new Set(played.filter((p) => (p >>> 8 & 0xF0) === 0x90 && p >>> 24).map((p) => (p >>> 8 & 15) + 1));
ok([2, 3, 4, 10].every((c) => kinds.has(c)), `start and clock come in: bass, pad, loops and beat go out (channels ${[...kinds]})`);
const steps = [];
for (const p of played) if ((p >>> 0 & 0xF) === 0xF) steps.push(p);
ok(steps.length === 0, "no clock is sent back");
a.midi(0xFC);
listen(400);
const before = played.length;
listen(4000);
ok(played.slice(before).every((p) => (p >>> 8 & 0xF0) !== 0x90 || !(p >>> 24)), "stop: no more notes");
const held = new Map();
for (const p of played) {
    const st = p >>> 8 & 0xFF, k = (st & 15) << 8 | p >>> 16 & 0x7F, on = (st & 0xF0) === 0x90 && p >>> 24;
    if (on) held.set(k, (held.get(k) ?? 0) + 1);
    else if ((st & 0xE0) === 0x80) held.set(k, Math.max(0, (held.get(k) ?? 0) - 1));
}
ok([...held.values()].every((n) => !n), "every note that went out has ended");
ok(a.x.rfm1_halted() === 0, "still running");

const seen = a.lcd();
let lit = 0, hue = 0;
seen.forEach((v) => {
    const c = (v & 0xFF) << 8 | v >> 8, r = (c >> 11) * 255 / 31, g = (c >> 5 & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    if (r + g + b < 60) return;
    lit++;
    if (!(r + 9 >= g && g + 9 >= b)) hue++;             // orange, from nearly black to nearly white
});
ok(lit > 500 && hue === 0, `a picture on the screen, in the one hue (${lit} lit, ${hue} of another)`);

// what is left is kept by itself, half a second after the last change, though keys are played all the time, and a host
// keeps the flash's image
a.press(OCT_UP);
ok(a.key(9) === 74, "the octave up");
for (let i = 0; i < 8; i++) a.key(9);
const b = start(a.flash());
b.run(4000);
ok(b.key(9) === 74, "kept, and there again in a second instance");
const e = start();                                      // and after five seconds, when a knob never rests
e.run(4000);
e.press(OCT_UP);
for (let i = 0; i < 28; i++) { e.turn(0, i % 2 ? -1 : 1); e.run(200); }
const g = start(e.flash());
g.run(4000);
ok(g.key(9) === 74, "kept while a knob never rests, too");

// PLACE goes round, click by click. RemoteFM1 can make 2 to 6 clicks of one notch of a mouse wheel, all at once: that
// is one place on. But two clicks that an FM-1 finds after 30 ms, busy with a picture, are real ones, and both count.
// The picture tells which place it is, by where the lines in it are, 8 x 8 pixels at a time
const look = () => {
    const lines = new Array(900).fill(0);
    b.run(3000);
    const light = Array.from(b.lcd(), (v) => (v & 7) << 3 | v >> 13);
    for (let i = 960; i < light.length; i++) {          // how much lighter than 4 pixels to the left, or above
        const more = light[i] - Math.min(light[i - 4], light[i - 960]) - 2;
        if (i % 240 >= 4 && more > 0) lines[(i / 1920 | 0) * 30 + (i % 240 >> 3)] += more;
    }
    const all = lines.reduce((sum, v) => sum + v);
    return lines.map((v) => v / all);
};
const places = [look()];
while (places.length < 3) { b.turn(PLACE, 1); places.push(look()); }
const round = [[1], [-1], [-1], [-1], [-1], [3], [2], [-6], [2, 30], [-2, 30]].map(([clicks, busy = 0]) => {
    b.turn(PLACE, clicks);
    b.skip(busy);
    const now = look(), apart = places.map((p) => p.reduce((sum, v, i) => sum + Math.abs(v - now[i]), 0));
    return apart.indexOf(Math.min(...apart)) + 1;
}).join(" ");
ok(round === "1 3 2 1 3 1 2 1 3 1", `PLACE goes round: one place a click, and one a notch of a wheel (${round})`);
const c = start();
c.run(4000);
ok(c.key(9) === 62, "a fresh one starts from the defaults");
const rest = c.run(1000);
c.press(PLAY);
const music = c.run(4000);
ok(music > 300 && music > 4 * rest, `PLAY: music (peak ${music}, ${rest} before)`);

// the card: RemoteFM1's directory leaves out whatever is not as it wants it, and says so only in a list of its own
const picture = file(card.image), wide = picture.readUInt32BE(16), high = picture.readUInt32BE(20);
ok(/^.{1,40}$/.test(card.tag) && /^.{1,600}$/.test(card.what),
    `the card's words: ${card.tag.length} and ${card.what.length} letters (40 and 600 at most)`);
ok("Synth Groovebox Chords Drums Other".split(" ").includes(card.category), `its category (${card.category})`);
ok(card.port.length <= 31 && file("app/fm1.toml").includes(`usb_product = "${card.port}"`), `its port (${card.port})`);
ok(picture.toString("latin1", 1, 4) === "PNG" && wide === high && wide >= 512 && picture.length <= 1 << 20,
    `its picture (${wide} x ${high}, ${picture.length} B)`);
ok(names.every((t) => /^[ -~]{0,5}$/.test(t)), "the panel's names draw best: five letters at most");

// the address of a screen reader's words is in the file for good: the site has to have them (docs/words, app/words.tsv)
const words = /https:\/\/[\w./-]+\/(words\/\w+\.json)/.exec(readFileSync(process.argv[2], "latin1"));
ok(words && words[0] === card.site + words[1] && existsSync(new URL(`../../docs/${words[1]}`, import.meta.url)),
    `the site has its words (${words?.[0]}, docs/${words?.[1]})`);
console.log(fails ? `${fails} FAILED` : "all ok");
process.exit(fails ? 1 : 0);
