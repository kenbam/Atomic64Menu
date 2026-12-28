//! Headless test rig for flashcart menus: scripted input, SD latency, audio gap log, PC sampling.
//! Enabled by setting RIG_SCRIPT. All timestamps are emulated milliseconds.
use crate::device::{self, cop0::COP0_COUNT_REG};
use std::io::Write;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{LazyLock, Mutex};

#[derive(Default)]
struct Segment {
    name: String,
    start: u64,
    flips: Vec<u64>,
    gaps: Vec<(u64, u64)>,
    sd_reads: u64,
    sd_read_sectors: u64,
    sd_writes: u64,
    sd_write_sectors: u64,
    sd_cycles: u64,
    peak: i32,
}

#[derive(Clone)]
enum Step {
    Wait(u32),
    Press(u32, u32),
    Shot(String),
    Record(String, u32),
    Mark(String),
    Fuzz(u64, u32, u32),
    Mem(u32, u32),
    Dump(String),
    Poke(u32, u32),
    Reset(bool),
    Draw(bool),
    Pak(usize, String),
    PakFail(u32),
    Controllers(u64),
    CardDead(u32),
    CardOut(bool),
    Slow(u32, u32),
    Quit,
}

pub struct Rig {
    steps: Vec<Step>,
    pos: usize,
    left: u32,
    buttons: u32,
    clock: u64,
    fuzz: u64,
    fuzz_left: u32,
    fuzz_mask: u32,
    record: String,
    record_every: u32,
    recorded: u32,
    seg: Segment,
    out: std::path::PathBuf,
    log: std::fs::File,
    wav: std::io::BufWriter<std::fs::File>,
    wav_bytes: u32,
    prof: std::io::BufWriter<std::fs::File>,
    last_origin: u32,
    first_field: bool,
    read_us: u64,
    write_us: u64,
    read_sector_ns: u64,
    write_sector_ns: u64,
    spike_every: u64,
    menu_back: bool,
    spike_us: u64,
    fail_every: u64,
    dead_from: u64,
    dead_count: u64,
    ops: u64,
    profiling: bool,
    exceptions: u32,
    watches: u32,
    last_watch: Option<u32>,
}

unsafe extern "C" {
    static mut rig_skip_draw: i32;
}

pub fn skip_draw() -> bool {
    unsafe { rig_skip_draw != 0 }
}

pub static RIG: LazyLock<Mutex<Option<Rig>>> = LazyLock::new(|| Mutex::new(Rig::new()));
pub static ACTIVE: LazyLock<bool> = LazyLock::new(|| std::env::var("RIG_SCRIPT").is_ok());

fn env_u64(name: &str, default: u64) -> u64 {
    std::env::var(name).ok().and_then(|v| v.parse().ok()).unwrap_or(default)
}

fn button(name: &str) -> u32 {
    name.split('+')
        .map(|n| match n {
            "R" => 1 << 0,
            "L" => 1 << 1,
            "D" => 1 << 2,
            "U" => 1 << 3,
            "START" => 1 << 4,
            "Z" => 1 << 5,
            "B" => 1 << 6,
            "A" => 1 << 7,
            "CR" => 1 << 8,
            "CL" => 1 << 9,
            "CD" => 1 << 10,
            "CU" => 1 << 11,
            "RT" => 1 << 12,
            "LT" => 1 << 13,
            // The stick, X80 or Y-80
            _ if n.starts_with(['X', 'Y']) => {
                let value = n[1..].parse::<i8>().expect("stick position") as u8 as u32;
                value << if n.starts_with('X') { 16 } else { 24 }
            }
            // The stick
            "SR" => 80 << 16,
            "SL" => (-80i8 as u8 as u32) << 16,
            "SU" => 80 << 24,
            "SD" => (-80i8 as u8 as u32) << 24,
            _ => panic!("unknown button {n}"),
        })
        .sum()
}

fn parse(text: &str) -> Vec<Step> {
    let mut out = vec![];
    let mut stack: Vec<(usize, u32)> = vec![];
    for line in text.lines() {
        let t: Vec<&str> = line.split('#').next().unwrap().split_whitespace().collect();
        let num = |i: usize, d: u32| t.get(i).and_then(|v| v.parse().ok()).unwrap_or(d);
        match t.first().copied() {
            None => {}
            Some("wait") => out.push(Step::Wait(num(1, 1))),
            // press BUTTONS [hold fields] [release fields]
            Some("press") => {
                out.push(Step::Press(button(t[1]), num(2, 4)));
                out.push(Step::Press(0, num(3, 6)));
            }
            Some("shot") => out.push(Step::Shot(t[1].into())),
            // record NAME [every N fields]: writes pictures NAME-0000 and on, until a record without a name
            Some("record") => out.push(Step::Record(t.get(1).copied().unwrap_or("").into(), num(2, 2))),
            Some("mark") => out.push(Step::Mark(t[1..].join(" "))),
            // fuzz SEED FIELDS [excluded buttons]
            Some("fuzz") => out.push(Step::Fuzz(
                num(1, 1) as u64,
                num(2, 600),
                t.get(3).map(|b| button(b)).unwrap_or(0),
            )),
            Some("repeat") => stack.push((out.len(), num(1, 1))),
            Some("end") => {
                let (from, n) = stack.pop().unwrap();
                let body = out[from..].to_vec();
                for _ in 1..n {
                    out.extend(body.iter().cloned());
                }
            }
            // mem ADDRESS BYTES: logs memory as the CPU sees it
            Some("mem") => out.push(Step::Mem(u32::from_str_radix(t[1], 16).unwrap(), num(2, 2))),
            // poke ADDRESS BYTE: changes memory as the CPU sees it
            Some("poke") => out.push(Step::Poke(
                u32::from_str_radix(t[1], 16).unwrap(),
                u32::from_str_radix(t[2], 16).unwrap(),
            )),
            Some("dump") => out.push(Step::Dump(t[1].into())),
            // draw 0: leaves out drawing, for runs that only look at memory
            Some("draw") => out.push(Step::Draw(num(1, 1) != 0)),
            Some("reset") => out.push(Step::Reset(false)),
            // menu: puts the menu back into cartridge memory and resets, to leave a game
            Some("menu") => out.push(Step::Reset(true)),
            // pak PORT none|rumble|FILE, with FILE in the output folder
            Some("pak") => out.push(Step::Pak(num(1, 1) as usize - 1, t[2..].join(" "))),
            // controllers N: how many are connected from now on. Needs RIG_CONTROLLERS.
            Some("controllers") => out.push(Step::Controllers(num(1, 1) as u64)),
            // pakfail N: every Nth pak command has a transfer error, 0 for none
            Some("pakfail") => out.push(Step::PakFail(num(1, 0))),
            // card dead [N]: every command to the card fails, for N fields or until card ok
            // card out, card in: the slot. After card in it has to be initialized, as on the SC64
            Some("card") => out.push(match t[1] {
                "dead" => Step::CardDead(num(2, u32::MAX)),
                "ok" => Step::CardDead(0),
                "out" => Step::CardOut(true),
                "in" => Step::CardOut(false),
                other => panic!("unknown card command {other}"),
            }),
            // slow MS [SKIP]: commands of the SC64 take this long, after the next SKIP
            Some("slow") => out.push(Step::Slow(num(1, 0), num(2, 0))),
            Some("quit") => out.push(Step::Quit),
            Some(other) => panic!("unknown rig command {other}"),
        }
    }
    out.push(Step::Quit);
    out
}

/// The count register starts again at 0 when a game or the menu starts. The time here goes on.
fn time(count: u64) -> u64 {
    static CLOCK: Mutex<(u64, u64)> = Mutex::new((0, 0)); // the last count, and the time when it was 0
    let mut clock = CLOCK.lock().unwrap();
    let (last, start) = *clock;
    if count < last / 2 {
        clock.1 = start + last;
    }
    clock.0 = count;
    clock.1 + count
}

impl Rig {
    fn new() -> Option<Rig> {
        let script = std::env::var("RIG_SCRIPT").ok()?;
        let out = std::path::PathBuf::from(std::env::var("RIG_OUT").unwrap_or("rig-out".into()));
        std::fs::create_dir_all(&out).unwrap();
        let mut wav = std::io::BufWriter::new(std::fs::File::create(out.join("audio.wav")).unwrap());
        wav.write_all(&[0; 44]).unwrap();
        Some(Rig {
            steps: parse(&std::fs::read_to_string(script).unwrap()),
            pos: 0,
            left: 0,
            buttons: 0,
            clock: 93750000,
            fuzz: 1,
            fuzz_left: 0,
            fuzz_mask: 0,
            record: String::new(),
            record_every: 0,
            recorded: 0,
            seg: Segment { name: "boot".into(), ..Default::default() },
            log: std::fs::File::create(out.join("events.log")).unwrap(),
            wav,
            wav_bytes: 0,
            prof: std::io::BufWriter::new(std::fs::File::create(out.join("profile.bin")).unwrap()),
            out,
            last_origin: 0,
            first_field: false,
            read_us: env_u64("RIG_SD_READ_US", 700),
            write_us: env_u64("RIG_SD_WRITE_US", 3000),
            read_sector_ns: env_u64("RIG_SD_READ_SECTOR_NS", 25000),
            write_sector_ns: env_u64("RIG_SD_WRITE_SECTOR_NS", 60000),
            spike_every: env_u64("RIG_SD_SPIKE_EVERY", 0),
            menu_back: false,
            spike_us: env_u64("RIG_SD_SPIKE_US", 100000),
            fail_every: env_u64("RIG_SD_FAIL_EVERY", 0),
            dead_from: env_u64("RIG_SD_DEAD_FROM", 0),
            dead_count: env_u64("RIG_SD_DEAD_COUNT", u64::MAX),
            ops: 0,
            profiling: env_u64("RIG_PROFILE", 0) != 0,
            exceptions: 0,
            watches: 0,
            last_watch: None,
        })
    }

    fn ms(&self, cycles: u64) -> f64 {
        cycles as f64 * 1000.0 / self.clock as f64
    }

    fn finish_segment(&mut self, now: u64, next: String) {
        let seg = std::mem::replace(&mut self.seg, Segment { name: next, start: now, ..Default::default() });
        let secs = self.ms(now - seg.start) / 1000.0;
        let mut d: Vec<f64> = seg.flips.windows(2).map(|w| self.ms(w[1] - w[0])).collect();
        d.sort_by(f64::total_cmp);
        let q = |p: f64| if d.is_empty() { 0.0 } else { d[((d.len() - 1) as f64 * p) as usize] };
        let gap_ms: f64 = seg.gaps.iter().map(|g| self.ms(g.1)).sum();
        let line = format!(
            "SEG {:<28} t={:7.2}s fps={:5.1} frame p50={:5.1} p95={:6.1} max={:7.1}ms | audio gaps={:<3} {:8.1}ms peak={:<5} | sd rd={}({}KB) wr={}({}KB) busy={:.0}ms",
            seg.name, secs, seg.flips.len() as f64 / secs.max(0.001), q(0.5), q(0.95), q(1.0),
            seg.gaps.len(), gap_ms, seg.peak, seg.sd_reads, seg.sd_read_sectors / 2, seg.sd_writes, seg.sd_write_sectors / 2,
            self.ms(seg.sd_cycles),
        );
        println!("{line}");
        let _ = writeln!(self.log, "{line}");
        let _ = std::io::stdout().flush();
    }

    fn close(&mut self) {
        use std::io::Seek;
        let n = self.wav_bytes;
        let mut h = vec![];
        h.extend(b"RIFF");
        h.extend((n + 36).to_le_bytes());
        h.extend(b"WAVEfmt ");
        h.extend(16u32.to_le_bytes());
        h.extend(1u16.to_le_bytes());
        h.extend(2u16.to_le_bytes());
        h.extend(44100u32.to_le_bytes());
        h.extend((44100u32 * 4).to_le_bytes());
        h.extend(4u16.to_le_bytes());
        h.extend(16u16.to_le_bytes());
        h.extend(b"data");
        h.extend(n.to_le_bytes());
        self.wav.flush().unwrap();
        self.wav.seek(std::io::SeekFrom::Start(0)).unwrap();
        self.wav.write_all(&h).unwrap();
        self.wav.flush().unwrap();
        self.prof.flush().unwrap();
    }
}

/// Reads RDRAM through the data cache.
fn peek(device: &device::Device, address: u32) -> u8 {
    let phys = (address & 0x7FFFFF) as u64;
    let line = device::cache::dcache_line(phys);
    let shift = 24 - (phys & 3) * 8;
    if device::cache::dcache_hit(device, line, phys) {
        return (device.memory.dcache[line].words[(phys >> 2 & 3) as usize] >> shift) as u8;
    }
    *device.rdram.mem.get(phys as usize ^ device.byte_swap).unwrap_or(&0)
}

fn screenshot(device: &device::Device, path: std::path::PathBuf, first_field: bool) {
    let regs = &device.vi.regs;
    let bytes = if regs[0] & 3 == 3 { 4 } else { 2 };
    let stride = (regs[2] & 0xFFF) as usize;
    // Pixels on the screen, times the scale. The stride can be twice as wide, to skip lines.
    let source = |limits: u32, scale: u32, half: usize| {
        let screen = (limits & 0x3FF).saturating_sub(limits >> 16 & 0x3FF) as usize / half;
        (screen * (scale & 0xFFF) as usize).div_ceil(1024).max(1)
    };
    let w = source(regs[9], regs[12], 1).min(stride.max(1));
    let h = source(regs[10], regs[13], 2);
    let mut origin = (regs[1] & 0xFFFFFF) as usize;
    if first_field && regs[0] & 0x40 != 0 {
        origin = origin.saturating_sub(stride * bytes); // RDK moves this field of an interlaced picture down by a line
    }
    crate::ui::video::check_rdram_read(origin as u32, (stride * h * bytes) as u32);
    let mut img = format!("P6 {w} {h} 255\n").into_bytes();
    let at = |a: usize| *device.rdram.mem.get(a ^ device.byte_swap).unwrap_or(&0);
    for i in 0..w * h {
        let a = origin + (i / w * stride + i % w) * bytes;
        if bytes == 4 {
            img.extend([at(a), at(a + 1), at(a + 2)]);
        } else {
            let p = (at(a) as u16) << 8 | at(a + 1) as u16;
            img.extend([11, 6, 1].map(|s| (((p >> s) & 31) << 3) as u8));
        }
    }
    std::fs::write(path, img).unwrap();
}

/// Logs the first exceptions that are not interrupts, system calls, TLB misses or FPU use.
pub fn exception(now: u64, cause: u32, pc: u32, address: u32) {
    let now = time(now);
    let code = cause >> 2 & 31;
    if matches!(code, 0 | 2 | 3 | 8 | 11) {
        return;
    }
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        rig.exceptions += 1;
        if rig.exceptions <= 40 {
            let t = rig.ms(now);
            let _ = writeln!(rig.log, "EXC {t:.1} code={code} pc={pc:08X} addr={address:08X}");
        }
    }
}

pub fn watch(now: u64, value: u32, pc: u32) {
    // cheat_early in cheat_engine.S does this every few microseconds until the game has its exception handler
    if (0x80000120..0x80000180).contains(&pc) {
        return;
    }
    let now = time(now);
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        if rig.last_watch == Some(value) {
            return;
        }
        rig.last_watch = Some(value);
        rig.watches += 1;
        if rig.watches <= 40 {
            let t = rig.ms(now);
            let _ = writeln!(rig.log, "WATCHLO {t:.1} {value:08X} pc={pc:08X}");
        }
    }
}

/// With RIG_LOW_READS=1: the places in a game that read the first KB of the memory, once for each address and length.
static LOW_READS: LazyLock<Option<Mutex<std::collections::HashSet<(u32, u32, u32)>>>> =
    LazyLock::new(|| std::env::var("RIG_LOW_READS").ok().map(|_| Default::default()));

/// The IPL3 loads the game: forget what the menu read.
pub fn low_start(device: &device::Device) {
    if let Some(seen) = LOW_READS.as_ref() {
        seen.lock().unwrap().clear();
        low_log(device, "LOWSTART".to_string());
    }
}

/// Value is the word for the CPU, and the length for a DMA.
pub fn low_read(device: &device::Device, from: &str, address: u32, value: u32) {
    if let Some(seen) = LOW_READS.as_ref() {
        let pc = device.cpu.pc as u32;
        let length = if from == "CPU" { 0 } else { value };
        let mut seen = seen.lock().unwrap();
        if seen.len() < 20000 && seen.insert((pc, address, length)) {
            low_log(device, format!("LOWREAD {from} {address:03X} {value:08X} pc={pc:08X}"));
        }
    }
}

fn low_log(device: &device::Device, line: String) {
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        let t = rig.ms(device.cpu.cop0.regs[COP0_COUNT_REG]);
        let _ = writeln!(rig.log, "{line} t={t:.1}");
    }
}

pub fn vi_field(device: &mut device::Device) {
    flashcart_field(device);
    let now = time(device.cpu.cop0.regs[COP0_COUNT_REG]);
    let mut guard = RIG.lock().unwrap();
    let Some(rig) = guard.as_mut() else { return };
    rig.clock = device.cpu.clock_rate;
    SLOT.lock().unwrap().field += 1;
    answer_request(device, rig);
    if !rig.record.is_empty() {
        if rig.recorded % rig.record_every == 0 {
            screenshot(device, rig.out.join(format!("{}-{:04}.ppm", rig.record, rig.recorded / rig.record_every)), rig.first_field);
        }
        rig.recorded += 1;
    }
    if rig.fuzz_left > 0 {
        rig.fuzz_left -= 1;
        if rig.fuzz_left % 5 == 0 {
            rig.fuzz ^= rig.fuzz << 13;
            rig.fuzz ^= rig.fuzz >> 7;
            rig.fuzz ^= rig.fuzz << 17;
            let r = rig.fuzz >> 20;
            // Weighted toward navigation, with releases in between.
            rig.buttons = if r & 1 == 0 { 0 } else { 1 << ((r >> 1) % 14) } & !rig.fuzz_mask;
        }
        return;
    }
    if rig.left > 0 {
        rig.left -= 1;
        return;
    }
    loop {
        let step = rig.steps.get(rig.pos).cloned().unwrap_or(Step::Quit);
        rig.pos += 1;
        match step {
            Step::Wait(n) => {
                rig.buttons = 0;
                rig.left = n;
                return;
            }
            Step::Press(b, n) => {
                rig.buttons = b;
                rig.left = n;
                return;
            }
            Step::Shot(name) => screenshot(device, rig.out.join(format!("{name}.ppm")), rig.first_field),
            Step::Record(name, every) => (rig.record, rig.record_every, rig.recorded) = (name, every, 0),
            Step::Mark(name) => rig.finish_segment(now, name),
            Step::Pak(port, what) => insert_pak(port, &what, &rig.out),
            Step::Controllers(number) => CONTROLLERS.store(number, Ordering::Relaxed),
            Step::PakFail(every) => PAKS.lock().unwrap().fail_every = every,
            Step::CardDead(fields) => {
                let mut slot = SLOT.lock().unwrap();
                slot.dead_until = slot.field.saturating_add(fields as u64);
                note_card(rig, now, &format!("dead for {fields} fields"));
            }
            Step::CardOut(out) => {
                let mut slot = SLOT.lock().unwrap();
                slot.inserted = !out;
                slot.initialized &= !out;
                if out {
                    let mut cart = FLASHCART.lock().unwrap();
                    cart.writeback = false;
                    cart.changed = None;
                }
                note_card(rig, now, if out { "out" } else { "in" });
            }
            Step::Slow(ms, skip) => {
                let mut cart = FLASHCART.lock().unwrap();
                cart.command_ms = ms;
                cart.slow_after = skip;
            }
            Step::Fuzz(seed, n, mask) => {
                rig.fuzz = seed.wrapping_mul(0x9E3779B97F4A7C15) | 1;
                rig.fuzz_left = n;
                rig.fuzz_mask = mask;
                return;
            }
            Step::Mem(address, len) => {
                let bytes: String = (address..address + len).map(|a| format!("{:02X}", peek(device, a))).collect();
                let t = rig.ms(now);
                let _ = writeln!(rig.log, "MEM {t:.0} {address:08X} {bytes} pc={:08X}", device.cpu.pc as u32);
            }
            Step::Dump(name) => {
                let bytes: Vec<u8> = (0..device.rdram.size).map(|a| peek(device, a)).collect();
                std::fs::write(rig.out.join(format!("{name}.ram")), bytes).unwrap();
            }
            Step::Poke(address, value) => {
                let phys = (address & 0x7FFFFF) as u64;
                let line = device::cache::dcache_line(phys);
                let shift = 24 - (phys & 3) * 8;
                if device::cache::dcache_hit(device, line, phys) {
                    let word = &mut device.memory.dcache[line].words[(phys >> 2 & 3) as usize];
                    *word = *word & !(0xFF << shift) | (value & 0xFF) << shift;
                }
                device.rdram.mem[phys as usize ^ device.byte_swap] = value as u8;
            }
            Step::Draw(on) => unsafe { rig_skip_draw = !on as i32 },
            Step::Reset(menu) => {
                rig.menu_back = menu;
                if menu {
                    // The bootloader reads the menu from the card.
                    let mut slot = SLOT.lock().unwrap();
                    slot.initialized = slot.inserted;
                }
                device::events::create_event(device, device::events::EVENT_TYPE_NMI, rig.clock / 2);
                device.cpu.cop0.regs[device::cop0::COP0_CAUSE_REG] |= device::cop0::COP0_CAUSE_IP4;
            }
            Step::Quit => {
                rig.finish_segment(now, "end".into());
                rig.close();
                device.cpu.running = false;
                if std::env::var("RIG_DUMP_CART").is_ok() {
                    std::fs::write(rig.out.join("cart.bin"), &device.cart.rom).unwrap();
                }
                save_paks(&rig.out);
                card_save();
                if let Ok(p) = std::env::var("RIG_SD_OUT") {
                    std::fs::write(p, &device.ui.storage.saves.sdcard.data).unwrap();
                }
                std::process::exit(0);
            }
        }
    }
}

/// With RIG_MENU=FILE the ROM of a run can be all of the cartridge memory, and what the bootloader reads from the card is FILE.
fn read_menu(rig: &Rig) -> Vec<u8> {
    let path = std::env::var_os("RIG_MENU").map_or(rig.out.join("menu.n64"), std::path::PathBuf::from);
    std::fs::read(path).unwrap()
}

/// A program can look into the cartridge memory while a game runs, as sc64deployer does over USB. It moves a file "request" to RIG_OUT
/// with a line "read ADDRESS LENGTH FILE", "write ADDRESS FILE", "press BUTTONS" or "quit", numbers in hex. The rig deletes it when it is done.
fn answer_request(device: &mut device::Device, rig: &mut Rig) {
    let path = rig.out.join("request");
    let Ok(text) = std::fs::read_to_string(&path) else { return };
    let words: Vec<&str> = text.split_whitespace().collect();
    let number = |i: usize| usize::from_str_radix(words[i], 16).expect("number in a request");
    let cart = &mut device.cart.rom;
    match words[0] {
        "read" => {
            // sc64deployer has the EEPROM at the same address
            const EEPROM: usize = 0x500_2000;
            let eeprom = &device.ui.storage.saves.eeprom.data;
            let bytes: Vec<u8> = (number(1)..number(1) + number(2))
                .map(|a| *a.checked_sub(EEPROM).and_then(|a| eeprom.get(a)).or(cart.get(a)).unwrap_or(&0))
                .collect();
            std::fs::write(rig.out.join(words[3]), bytes).unwrap();
        }
        "write" => {
            for (i, byte) in std::fs::read(rig.out.join(words[2])).unwrap().iter().enumerate() {
                cart_write(cart, number(1) + i, *byte);
            }
        }
        "press" => {
            rig.steps.insert(rig.pos, Step::Press(button(words[1]), 10));
            rig.left = 0;
        }
        "quit" => {
            rig.steps.insert(rig.pos, Step::Quit);
            rig.left = 0;
        }
        other => panic!("unknown request {other}"),
    }
    std::fs::remove_file(&path).unwrap();
}

/// Only at the reset itself. Before it, the running program can still load a game over the menu.
pub fn on_reset(device: &mut device::Device) {
    let mut guard = RIG.lock().unwrap();
    let Some(rig) = guard.as_mut() else { return };
    if std::mem::take(&mut rig.menu_back) {
        let rom = read_menu(rig);
        device.cart.rom[..rom.len()].copy_from_slice(&rom);
    }
}

pub fn input() -> u32 {
    RIG.lock().unwrap().as_ref().map_or(0, |r| r.buttons)
}

pub fn origin_write(now: u64, origin: u32, field: u64) {
    let now = time(now);
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        // Interlaced fields shift the origin by a line; only count real buffer flips.
        if origin.abs_diff(rig.last_origin) > 0x2000 {
            if let Some(&last) = rig.seg.flips.last() {
                let (t, d) = (rig.ms(last), rig.ms(now - last));
                if d > 60.0 {
                    let _ = writeln!(rig.log, "SLOW at={t:.0} dur={d:.0} seg={}", rig.seg.name);
                }
            }
            rig.seg.flips.push(now);
        }
        rig.last_origin = origin;
        rig.first_field = field == 0;
    }
}

/// Where the results go, and the name of the last mark.
pub fn place() -> (std::path::PathBuf, String) {
    RIG.lock().unwrap().as_ref().map_or_else(Default::default, |rig| (rig.out.clone(), rig.seg.name.clone()))
}

/// Milliseconds of the emulated console.
pub fn ms_now(count: u64) -> u64 {
    RIG.lock().unwrap().as_ref().map_or(0, |rig| rig.ms(count) as u64)
}

pub fn note(text: &str) {
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        let _ = writeln!(rig.log, "{text}");
    }
}

/// Returns (cycles the command stays busy, whether it fails).
/// Returns how long a command takes, and its error, 0 for none.
pub fn sd_op(write: bool, sectors: u64) -> (u64, u32) {
    let mut guard = RIG.lock().unwrap();
    let Some(rig) = guard.as_mut() else { return (0, 0) };
    rig.ops += 1;
    let (base, per) = if write { (rig.write_us, rig.write_sector_ns) } else { (rig.read_us, rig.read_sector_ns) };
    let mut us = base + sectors * per / 1000;
    if rig.spike_every != 0 && rig.ops % rig.spike_every == 0 {
        us += rig.spike_us;
    }
    let cycles = us * rig.clock / 1_000_000;
    if write {
        rig.seg.sd_writes += 1;
        rig.seg.sd_write_sectors += sectors;
    } else {
        rig.seg.sd_reads += 1;
        rig.seg.sd_read_sectors += sectors;
    }
    rig.seg.sd_cycles += cycles;
    let slot = SLOT.lock().unwrap();
    let dead = slot.field < slot.dead_until
        || (rig.dead_from != 0 && rig.ops >= rig.dead_from && rig.ops - rig.dead_from < rig.dead_count);
    let error = if !slot.initialized {
        0x02000002
    } else if dead || (rig.fail_every != 0 && rig.ops % rig.fail_every == 0) {
        if write { 0x02000017 } else { 0x02000014 }
    } else {
        0
    };
    (cycles, error)
}

pub fn audio(samples: &[i16]) {
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        for s in samples {
            rig.wav.write_all(&s.to_le_bytes()).unwrap();
            rig.seg.peak = rig.seg.peak.max((*s as i32).abs());
        }
        rig.wav_bytes += samples.len() as u32 * 2;
    }
}

pub fn audio_gap(now: u64, cycles: u64, freq: u64) {
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        rig.seg.gaps.push((now, cycles));
        let (t, d) = (rig.ms(now - cycles), rig.ms(cycles));
        let _ = writeln!(rig.log, "GAP at={t:.1} dur={d:.2}");
        let n = (cycles * freq / rig.clock).min(freq * 5) as usize * 4;
        rig.wav.write_all(&vec![0; n]).unwrap();
        rig.wav_bytes += n as u32;
    }
}

pub fn profiling() -> bool {
    RIG.lock().unwrap().as_ref().is_some_and(|r| r.profiling)
}

pub fn sample(now: u64, pc: u32, ra: u32) {
    let now = time(now);
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        let t = (now * 1000 / rig.clock) as u32;
        for v in [t, pc, ra] {
            rig.prof.write_all(&v.to_le_bytes()).unwrap();
        }
        let from = env_u64("RIG_CACHE_LINES", 0) as u32;
        let on = from > 0 && t >= from && t < from + 100;
        if LINES_ON.swap(on, std::sync::atomic::Ordering::Relaxed) && !on {
            std::fs::write(rig.out.join("cache_lines.bin"), std::mem::take(&mut *LINES.lock().unwrap())).unwrap();
        }
    }
}

pub static LINES_ON: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
static LINES: Mutex<Vec<u8>> = Mutex::new(Vec::new());

/// Every line of 32 bytes that the program runs through, in order. See cache_lines.py.
pub fn cache_line(line: u32) {
    let mut lines = LINES.lock().unwrap();
    if !lines.ends_with(&line.to_le_bytes()) {
        lines.extend(line.to_le_bytes());
    }
}

pub fn isviewer(now: u64, text: &str) {
    let now = time(now);
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        let t = rig.ms(now);
        let _ = writeln!(rig.log, "LOG {t:.1} {}", text.trim_end());
    }
}

static IDLE_SINCE: Mutex<Option<u64>> = Mutex::new(None);

pub fn audio_idle(now: u64) {
    *IDLE_SINCE.lock().unwrap() = Some(time(now));
}

pub fn audio_start(now: u64, freq: u64) {
    let now = time(now);
    if let Some(t) = IDLE_SINCE.lock().unwrap().take() {
        if now > t {
            audio_gap(now, now - t, freq);
        }
    }
}

/// The slot of the card. Error codes are those of the SC64 firmware.
struct Slot {
    inserted: bool,
    initialized: bool,
    field: u64,
    dead_until: u64,
}

static SLOT: LazyLock<Mutex<Slot>> = LazyLock::new(|| {
    let inserted = env_u64("RIG_CARD_OUT", 0) == 0;
    // The bootloader read the menu from the card.
    Mutex::new(Slot { inserted, initialized: inserted, field: 0, dead_until: 0 })
});

fn note_card(rig: &mut Rig, now: u64, text: &str) {
    let t = rig.ms(now);
    let _ = writeln!(rig.log, "SLOT {t:.1} {text}, command {}", rig.ops);
}

/// Initialize the card or let go of it. Returns an error of the firmware, 0 for none.
pub fn card_init(on: bool) -> u32 {
    let mut slot = SLOT.lock().unwrap();
    slot.initialized = on && slot.inserted && slot.field >= slot.dead_until;
    if !on || slot.initialized {
        0
    } else if slot.inserted {
        0x0200001B
    } else {
        0x02000001
    }
}

/// Bits: inserted, initialized, SDHC
pub fn card_status() -> u32 {
    let slot = SLOT.lock().unwrap();
    4 | ((slot.initialized as u32) << 1) | slot.inserted as u32
}

/// The write-back of the SC64 and its settings for the play time. Times are in fields.
struct Flashcart {
    fields: u64,
    writeback: bool,
    changed: Option<u64>,
    settings: [u32; 4],
    counted_from: u64,
    command_ms: u32,
    slow_after: u32,
}

static FLASHCART: Mutex<Flashcart> =
    Mutex::new(Flashcart { fields: 0, writeback: false, changed: None, settings: [0; 4], counted_from: 0, command_ms: 0, slow_after: 0 });

const SETTING_PLAYTIME_ACTIVE: usize = 1;
const SETTING_PLAYTIME_SECONDS: usize = 3;
static WRITEBACK_FIELDS: LazyLock<u64> = LazyLock::new(|| env_u64("RIG_WRITEBACK_MS", 1000) * 60 / 1000);

pub fn load_menu(rom: &mut [u8]) {
    let guard = RIG.lock().unwrap();
    let Some(rig) = guard.as_ref() else { return };
    let menu = read_menu(rig);
    rom[..menu.len()].copy_from_slice(&menu);
}

pub fn writeback_enable(on: bool) {
    let mut cart = FLASHCART.lock().unwrap();
    cart.writeback = on;
    cart.changed = None;
}

/// How long a command takes, in cycles.
pub fn command_time(command: char, data: [u32; 2]) -> u64 {
    let mut cart = FLASHCART.lock().unwrap();
    if cart.command_ms == 0 {
        return 0;
    }
    if cart.slow_after > 0 {
        cart.slow_after -= 1;
        return 0;
    }
    note(&format!("SC64 slow {command} {} {}", data[0], data[1]));
    cart.command_ms as u64 * RIG.lock().unwrap().as_ref().unwrap().clock / 1000
}

pub fn save_changed() {
    let mut cart = FLASHCART.lock().unwrap();
    if cart.writeback {
        if cart.changed.is_none() {
            note(&format!("SAVE changes field={}", cart.fields));
        }
        cart.changed = Some(cart.fields);
    }
}

pub fn writeback_pending() -> bool {
    FLASHCART.lock().unwrap().changed.is_some()
}

pub fn get_setting(id: u32) -> Option<u32> {
    note(&format!("SC64 setting {id} read"));
    let cart = FLASHCART.lock().unwrap();
    let mut value = *cart.settings.get(id as usize)?;
    if id as usize == SETTING_PLAYTIME_SECONDS && cart.settings[SETTING_PLAYTIME_ACTIVE] != 0 {
        value += ((cart.fields - cart.counted_from) / 60) as u32;
    }
    Some(value)
}

pub fn set_setting(id: u32, value: u32) -> bool {
    note(&format!("SC64 setting {id} = {value}"));
    let mut cart = FLASHCART.lock().unwrap();
    if cart.settings[SETTING_PLAYTIME_ACTIVE] != 0 {
        // Stopping the clock keeps the time, as in the firmware
        cart.settings[SETTING_PLAYTIME_SECONDS] += ((cart.fields - cart.counted_from) / 60) as u32;
    }
    cart.counted_from = cart.fields;
    cart.settings.get_mut(id as usize).map(|setting| *setting = value).is_some()
}

/// SRAM and FlashRAM are the end of the memory behind the ROM, at offset 0x03FE0000.
pub fn save_in_rom(saves: &crate::ui::storage::Saves, save_type: u32, offset: u32) -> Option<u8> {
    let data = match save_type {
        3 | 5 | 6 => &saves.sram.data,
        4 => &saves.flash.data,
        _ => return None,
    };
    data.get(offset.checked_sub(0x03FE_0000)? as usize).copied()
}

/// Writes a changed save to the card, some time after the last change.
fn flashcart_field(device: &device::Device) {
    let mut cart = FLASHCART.lock().unwrap();
    cart.fields += 1;
    if !cart.changed.is_some_and(|changed| cart.fields - changed >= *WRITEBACK_FIELDS) {
        return;
    }
    note(&format!("SAVE on card, last change field={}", cart.changed.take().unwrap()));
    let saves = &device.ui.storage.saves;
    let data = match device.cart.sc64.cfg[device::cart::sc64::SC64_SAVE_TYPE as usize] {
        1 => &saves.eeprom.data[..512],
        2 => &saves.eeprom.data[..2048],
        4 => &saves.flash.data[..],
        _ => &saves.sram.data[..],
    };
    for (data, sector) in data.chunks_exact(512).zip(&device.cart.sc64.writeback_sector) {
        if *sector != 0 && card_active() {
            card_write(*sector as u64, data);
        }
    }
}

/// What the panel of src/suspend must not change in a game.
#[derive(Clone, PartialEq)]
struct GameState {
    memory: Vec<u8>,
    registers: Vec<u64>,
    interrupts: u32,
}

static GAME: Mutex<Option<GameState>> = Mutex::new(None);
const PANEL_CODE: [std::ops::Range<usize>; 2] = [0x190..0x300, 0x360..0x3F0];

/// The panel unlocks the SC64 before it touches the game, and locks it when all is put back.
pub fn panel_check(device: &device::Device, opens: bool) {
    let pc = device.cpu.pc as usize & 0x1FFFFFFF;
    if !PANEL_CODE.iter().any(|code| code.contains(&pc)) {
        return;
    }
    crate::ui::video::check_rdram_read(0, device.rdram.size);
    let mut memory: Vec<u8> = (0..device.rdram.size).map(|a| peek(device, a)).collect();
    PANEL_CODE.iter().for_each(|code| memory[code.clone()].fill(0));
    // Without those that stub.S saves itself
    let mut registers: Vec<u64> =
        (0..32).filter(|i| !matches!(i, 8 | 9 | 10 | 26 | 27)).map(|i| device.cpu.gpr[i]).collect();
    registers.extend([device.cpu.lo, device.cpu.hi]);
    registers.extend([COP0_COMPARE_REG, device::cop0::COP0_STATUS_REG, device::cop0::COP0_EPC_REG, device::cop0::COP0_WATCHLO_REG]
        .map(|i| device.cpu.cop0.regs[i]));
    // Without Status.FR the game can't see the odd ones
    let step = if device.cpu.cop0.regs[device::cop0::COP0_STATUS_REG as usize] & (1 << 26) != 0 { 1 } else { 2 };
    registers.extend(device.cpu.cop1.fgr.iter().step_by(step));
    registers.push(device.cpu.cop1.fcr31 as u64);
    // With RIG_PANEL_RAM=1: the memory at both ends, to compare a suspended game with the one that goes on later
    if std::env::var("RIG_PANEL_RAM").is_ok()
        && let Some(rig) = RIG.lock().unwrap().as_ref()
    {
        let name = if opens { "open" } else { "close" };
        std::fs::write(rig.out.join(format!("{name}.ram")), &memory).unwrap();
        std::fs::write(rig.out.join(format!("{name}.txt")), format!("{registers:X?}\n")).unwrap();
    }
    let state = GameState { memory, registers, interrupts: device.mi.regs[device::mi::MI_INTR_REG] };
    let mut game = GAME.lock().unwrap();
    if opens {
        *game = Some(state);
        return;
    }
    let Some(before) = game.take() else { return };
    let changed: Vec<usize> = (0..state.memory.len()).filter(|&a| state.memory[a] != before.memory[a]).collect();
    let registers = state.registers != before.registers;
    let lost = before.interrupts & !state.interrupts;
    let transfer = state.interrupts & device::mi::MI_INTR_PI;
    if let Some(rig) = RIG.lock().unwrap().as_mut() {
        let _ = writeln!(rig.log, "PANEL changed bytes={} first={:08X} registers={registers} interrupts={:X}",
            changed.len(), changed.first().unwrap_or(&0), lost | transfer);
    }
}

const COP0_COMPARE_REG: usize = 11;

/// SD card image that is never modified: written sectors stay in memory.
struct Card {
    file: std::fs::File,
    written: std::collections::HashMap<u64, [u8; 512]>,
}

static CARD: std::sync::LazyLock<Option<std::sync::Mutex<Card>>> = std::sync::LazyLock::new(|| {
    let path = std::env::var_os("RIG_CARD")?;
    let file = std::fs::File::open(path).expect("RIG_CARD");
    let mut written = std::collections::HashMap::new();
    if let Some(state) = std::env::var_os("RIG_CARD_STATE")
        && let Ok(data) = std::fs::read(state)
    {
        for entry in data.chunks_exact(8 + 512) {
            written.insert(u64::from_le_bytes(entry[..8].try_into().unwrap()), entry[8..].try_into().unwrap());
        }
    }
    Some(std::sync::Mutex::new(Card { file, written }))
});

/// Keeps the written sectors in RIG_CARD_STATE, so that the next run continues with this card.
fn card_save() {
    let (Some(path), Some(card)) = (std::env::var_os("RIG_CARD_STATE"), CARD.as_ref()) else { return };
    let mut data = vec![];
    for (sector, contents) in &card.lock().unwrap().written {
        data.extend(sector.to_le_bytes());
        data.extend(contents);
    }
    std::fs::write(path, data).unwrap();
}

pub fn card_active() -> bool {
    CARD.is_some()
}

/// Writes to the cartridge memory of a flashcart. The emulator itself keeps written bytes in a map,
/// which takes too much memory for a whole ROM.
pub fn cart_write(rom: &mut Vec<u8>, address: usize, value: u8) -> bool {
    if !card_active() {
        return false;
    }
    if rom.len() <= address {
        rom.resize(128 * 1024 * 1024, 0);
    }
    if let Some(byte) = rom.get_mut(address) {
        *byte = value;
    }
    true
}

static BYTE_SWAP: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

pub fn set_byte_swap(on: bool) {
    BYTE_SWAP.store(on, std::sync::atomic::Ordering::Relaxed);
}

pub fn card_read(sector: u64, data: &mut [u8]) {
    use std::os::unix::fs::FileExt;
    let card = CARD.as_ref().unwrap().lock().unwrap();
    card.file.read_exact_at(data, sector * 512).expect("card image read");
    for (i, out) in data.chunks_exact_mut(512).enumerate() {
        if let Some(s) = card.written.get(&(sector + i as u64)) {
            out.copy_from_slice(s);
        }
    }
    if BYTE_SWAP.load(std::sync::atomic::Ordering::Relaxed) {
        data.chunks_exact_mut(2).for_each(|pair| pair.swap(0, 1));
    }
}

pub fn card_write(sector: u64, data: &[u8]) {
    let mut card = CARD.as_ref().unwrap().lock().unwrap();
    for (i, s) in data.chunks_exact(512).enumerate() {
        card.written.insert(sector + i as u64, s.try_into().unwrap());
    }
}

/// What is in a controller. Memory paks have one or more banks of 32 KB.
#[derive(Clone, PartialEq)]
enum Pak {
    None,
    Rumble,
    Memory { data: Vec<u8>, bank: usize },
}

struct Paks {
    ports: [Pak; 4],
    changed: [bool; 4],
    fail_every: u32,
    commands: u32,
}

static PAKS: Mutex<Paks> = Mutex::new(Paks {
    ports: [Pak::None, Pak::None, Pak::None, Pak::None],
    changed: [false; 4],
    fail_every: 0,
    commands: 0,
});

/// Without it, port 1 has the pak of the emulator. With it, the paks come from the script.
static USE_PAKS: LazyLock<bool> = LazyLock::new(|| *ACTIVE && std::env::var("RIG_CONTROLLERS").is_ok());

/// RIG_PAK_LOG=1 writes every command to a pak in the log.
static LOG_PAKS: LazyLock<bool> = LazyLock::new(|| env_u64("RIG_PAK_LOG", 0) != 0);

pub fn use_paks() -> bool {
    *USE_PAKS
}

/// What the menu loads from the card for the game.
pub fn save_in_rom_write(saves: &mut crate::ui::storage::Saves, save_type: u32, offset: u32, value: u8) -> bool {
    let data = match save_type {
        3 | 5 | 6 => &mut saves.sram.data,
        4 => &mut saves.flash.data,
        _ => return false,
    };
    match offset.checked_sub(0x03FE_0000).and_then(|i| data.get_mut(i as usize)) {
        Some(byte) => *byte = value,
        None => return false,
    }
    true
}

static CONTROLLERS: LazyLock<AtomicU64> = LazyLock::new(|| AtomicU64::new(env_u64("RIG_CONTROLLERS", 1)));

pub fn controller_connected(port: usize) -> bool {
    (port as u64) < CONTROLLERS.load(Ordering::Relaxed)
}

/// Who asks for a pak? While a game has the panel, the watch is set. The menu never sets it.
pub fn pak_command(device: &device::Device, port: usize, tx: &[u8]) {
    if tx.len() < 3 || !(2..=3).contains(&tx[0]) {
        return;
    }
    let who = if device.cpu.cop0.regs[device::cop0::COP0_WATCHLO_REG] != 0 { "game" } else { "menu" };
    let what = if tx[0] == 2 { "read" } else { "write" };
    note(&format!("PAK {who} port={} {what} {:02X}{:02X}", port + 1, tx[1], tx[2] & 0xE0));
}

/// Every new kind of transfer for the controllers, before the answers are in it.
pub fn pif_commands(headers: &[Option<usize>], ram: &[u8]) {
    static SEEN: Mutex<Vec<Vec<(usize, usize, u8)>>> = Mutex::new(Vec::new());
    let shape = headers.iter().enumerate().filter_map(|(port, header)| header.map(|at| (port, at, *ram.get(at + 2).unwrap_or(&0)))).collect();
    let mut seen = SEEN.lock().unwrap();
    if seen.len() < 60 && !seen.contains(&shape) {
        seen.push(shape);
        note(&format!("JOYBUS {}", ram.iter().map(|b| format!("{b:02X}")).collect::<String>()));
    }
}

fn insert_pak(port: usize, what: &str, out: &std::path::Path) {
    assert!(use_paks(), "the pak command needs RIG_CONTROLLERS=N");
    let mut paks = PAKS.lock().unwrap();
    paks.ports[port] = match what {
        "none" => Pak::None,
        "rumble" => Pak::Rumble,
        file => Pak::Memory { data: std::fs::read(out.join(file)).expect("pak file"), bank: 0 },
    };
    paks.changed[port] = true;
}

fn save_paks(out: &std::path::Path) {
    for (port, pak) in PAKS.lock().unwrap().ports.iter().enumerate() {
        if let Pak::Memory { data, .. } = pak {
            std::fs::write(out.join(format!("pak{}.bin", port + 1)), data).unwrap();
        }
    }
}

/// The last byte of the reply to a status command: a pak is there, none, or it is new.
pub fn pak_status(port: usize) -> u8 {
    let mut paks = PAKS.lock().unwrap();
    let changed = std::mem::take(&mut paks.changed[port]);
    match paks.ports[port] {
        Pak::None => 2,
        _ if changed => 3,
        _ => 1,
    }
}

/// Reads or writes 32 bytes. Returns whether the checksum in the reply is right.
pub fn pak_transfer(port: usize, address: u16, data: &mut [u8], write: bool) -> bool {
    let mut paks = PAKS.lock().unwrap();
    paks.commands += 1;
    let failed = paks.fail_every != 0 && paks.commands % paks.fail_every == 0;
    if *LOG_PAKS {
        println!("PAKCMD {} {} {address:04X}", port + 1, if write { "write" } else { "read" });
    }
    match &mut paks.ports[port] {
        Pak::None => return false,
        Pak::Rumble => {
            if !write {
                data.fill(if address & 0xF000 == 0x8000 { 0x80 } else { 0 });
            }
        }
        Pak::Memory { data: memory, bank } => {
            let banks = memory.len() / 0x8000;
            let offset = *bank * 0x8000 + address as usize;
            if address == 0x8000 && write {
                *bank = data[0] as usize % banks;
            } else if address >= 0x8000 {
                if !write {
                    data.fill(0);
                }
            } else if failed {
                // Neither side can trust what arrived.
            } else if write {
                memory[offset..offset + data.len()].copy_from_slice(data);
            } else {
                data.copy_from_slice(&memory[offset..offset + data.len()]);
            }
        }
    }
    !failed
}
