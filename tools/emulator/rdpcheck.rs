//! Checks what the menu gives the RDP and the RSP. Turned on with RIG_RDP=1.
//!
//! A real RDP reads commands and textures later than this emulator, and hangs on some commands. So every buffer is hashed when
//! the RDP is sent there, and again when it reports the end of the frame. With RIG_HEAP=MALLOC,FREE,MEMALIGN,REALLOC
//! (addresses of the _r functions, in hex) it also knows which memory is free. RIG_RDP_SLOW=N makes the RDP N times slower.

use crate::{device, testrig};
use std::collections::{HashMap, HashSet};
use std::io::Write;
use std::sync::{LazyLock, Mutex};

pub static ON: LazyLock<bool> = LazyLock::new(|| std::env::var("RIG_RDP").is_ok_and(|v| v != "0"));
pub static SLOW: LazyLock<u64> = LazyLock::new(|| std::env::var("RIG_RDP_SLOW").ok().and_then(|v| v.parse().ok()).unwrap_or(1));
pub static HEAP: LazyLock<Option<[u32; 4]>> = LazyLock::new(|| {
    let list: Vec<u32> = std::env::var("RIG_HEAP").ok()?.split(',').map(|v| u32::from_str_radix(v, 16).expect("RIG_HEAP")).collect();
    Some(list.try_into().expect("RIG_HEAP needs four addresses"))
});
/// With RIG_RDP_ALL=1 the commands in blocks go to dynamic.bin too.
static RECORD_ALL: LazyLock<bool> = LazyLock::new(|| std::env::var("RIG_RDP_ALL").is_ok());
/// The address of rspq_rdp_dynamic_buffers.
static DYNAMIC: LazyLock<Option<u32>> = LazyLock::new(|| u32::from_str_radix(&std::env::var("RIG_RDP_DYNAMIC").ok()?, 16).ok());
static STATE: LazyLock<Mutex<Check>> = LazyLock::new(|| Mutex::new(Check::default()));

const LENGTHS: [usize; 64] = {
    let mut lengths = [1; 64];
    let mut i = 0;
    while i < 8 {
        lengths[8 + i] = 4 + (i & 1) * 2 + ((i >> 1) & 1) * 8 + ((i >> 2) & 1) * 8;
        i += 1;
    }
    lengths[0x24] = 2;
    lengths[0x25] = 2;
    lengths
};

#[derive(Clone, Copy, PartialEq, Debug)]
enum Kind {
    Commands,
    Texture,
    Target,
}

struct Use {
    kind: Kind,
    start: usize,
    end: usize,
    hash: u64,
    count: u64,
}

struct Call {
    back: u32,
    stack: u32,
    size: u32,
}

#[derive(Default)]
struct Check {
    uses: Vec<Use>,
    command_pages: Vec<u16>, // How many command buffers are in every 4 KB
    last_target: (usize, usize),
    ending: usize, // Uses before the last SYNC_FULL
    syncing: Option<u64>, // Since when a SYNC_FULL runs
    targets: Vec<(usize, usize, u32)>,
    frame: u32,
    partial: Vec<u64>,
    last_end: usize,
    run: (usize, usize), // Commands without a jump
    run_ops: Vec<(usize, u32)>,
    run_words: Vec<u64>,
    saved: HashSet<u64>,
    saved_bytes: usize,
    runs: HashMap<String, (u32, usize)>, // How many long ones, and the longest
    ends: HashMap<String, u32>,
    tex: (usize, usize, u32), // address, width, size
    col: (usize, usize, u32),
    has_col: bool,
    modes: u64,
    clip: (i32, i32, i32, i32), // 10.2
    tile_busy: [bool; 8],
    tile_place: [(usize, usize); 8], // address and line in the texture memory
    tile_lines: [usize; 8],
    memory_busy: Vec<bool>, // For every 8 bytes of the texture memory
    pipe_busy: bool,
    said: HashMap<String, u32>,
    lists: u64,
    last_count: u64,
    menu: Option<u32>, // The first instruction of malloc
    commands: u64,
    calls: Vec<Call>,
    live: HashMap<u32, u32>,
    freed: Vec<u8>, // For every 8 bytes
    freed_by: HashMap<u32, String>,
}

fn hash(memory: &[u8]) -> u64 {
    let mut h = 0xcbf29ce484222325u64;
    for part in memory.chunks(8) {
        let mut word = [0; 8];
        word[..part.len()].copy_from_slice(part);
        h = (h ^ u64::from_ne_bytes(word)).wrapping_mul(0x9E3779B97F4A7C15);
        h ^= h >> 29;
    }
    h
}

fn count(device: &device::Device) -> u64 {
    device.cpu.cop0.regs[device::cop0::COP0_COUNT_REG]
}

/// What the CPU sees at this address, without changing its cache.
fn peek(device: &device::Device, address: u32) -> u32 {
    let phys = (address & 0x1FFFFFFC) as usize;
    let line = device::cache::dcache_line(address as u64);
    if device::cache::dcache_hit(device, line, phys as u64) {
        return device.memory.dcache[line].words[(phys >> 2) & 3];
    }
    device.rdram.mem.get(phys..phys + 4).map_or(0, |b| u32::from_ne_bytes(b.try_into().unwrap()))
}

/// Return addresses, most likely: words on the stack that point behind a call.
fn callers(device: &device::Device) -> String {
    let mut out = format!("{:x} {:x}", device.cpu.pc as u32, device.cpu.gpr[31] as u32);
    let stack = device.cpu.gpr[29] as u32;
    let mut found = 0;
    for i in 0..400 {
        let word = peek(device, stack.wrapping_add(i * 4));
        if (0x80000400..0x80200000).contains(&word) && word % 4 == 0 {
            let call = peek(device, word - 8);
            if call >> 26 == 3 || (call >> 26 == 0 && call & 0x3F == 9) {
                out += &format!(" {word:x}");
                found += 1;
                if found == 10 {
                    break;
                }
            }
        }
    }
    out
}

impl Check {
    /// False while a game runs. A reset starts with an empty heap.
    fn is_on(&mut self, device: &device::Device) -> bool {
        let now = count(device);
        if now < self.last_count / 2 {
            let old = std::mem::take(self);
            self.said = old.said;
            self.menu = old.menu;
            self.frame = old.frame;
            self.lists = old.lists;
            self.commands = old.commands;
            self.ends = old.ends;
            self.saved = old.saved;
            self.saved_bytes = old.saved_bytes;
            self.runs = old.runs;
            RETURNS.store(false, std::sync::atomic::Ordering::Relaxed);
        }
        self.last_count = now;
        let Some(heap) = *HEAP else { return true };
        let word = peek(device, heap[0]);
        if self.menu.is_none() && word != 0 && !self.freed.is_empty() {
            self.menu = Some(word);
        }
        self.menu.is_none_or(|m| m == word)
    }

    /// Each kind of fault a few times, then only how often it came.
    fn say(&mut self, device: &device::Device, what: &str, detail: String) {
        let times = self.said.entry(what.to_string()).or_insert(0);
        *times += 1;
        if *times <= 12 || times.is_power_of_two() {
            testrig::note(&format!("RDPCHECK {what} #{times} at={} {detail}", testrig::ms_now(count(device))));
        }
    }

    /// What the RDP does just before the end of a frame, by kind.
    fn before_nothing(&mut self, device: &device::Device) {
        let (start, end) = self.run;
        let dynamic = self.is_dynamic(device, start);
        let mode = (self.modes >> 52) & 3;
        let ops: Vec<String> = self.run_ops.iter().map(|(op, n)| if *n > 1 { format!("{op:02x}*{n}") } else { format!("{op:02x}") }).collect();
        let last = ops[ops.len().saturating_sub(6)..].join(" ");
        let kind = if dynamic { format!("dynamic {}00 bytes", (end - start) / 256) } else { "block or raw".to_string() };
        let last = last.split(' ').map(|o| o.split('*').next().unwrap()).collect::<Vec<_>>().join(" ");
        let key = format!("{kind} mode {mode} ends {last}");
        let times = self.ends.entry(key.clone()).or_insert(0);
        *times += 1;
        if *times <= 2 || times.is_power_of_two() {
            let from = ops.len().saturating_sub(120);
            testrig::note(&format!("RDPEND {key} #{times} at={} {start:x}-{end:x} {}", testrig::ms_now(count(device)), ops[from..].join(" ")));
        }
    }

    fn is_dynamic(&self, device: &device::Device, start: usize) -> bool {
        DYNAMIC.is_some_and(|at| (0..2).any(|i| (peek(device, at + i * 4) & 0x1FFFFFFF) as usize == start))
    }

    /// The commands that the RSP wrote, in dynamic.bin for a replay: for every run without a jump the four words
    /// 52445042, frame, start and length in bytes, then the commands. The same ones only once.
    fn save_run(&mut self, device: &device::Device, before_nothing: bool) {
        let size = self.run_words.len() * 8;
        if size < 256 || !*RECORD_ALL && !self.is_dynamic(device, self.run.0) {
            return;
        }
        let (out, scene) = testrig::place();
        let bytes: Vec<u8> = self.run_words.iter().flat_map(|w| w.to_be_bytes()).collect();
        if self.saved_bytes < 256 << 20 && self.saved.insert(hash(&bytes)) {
            if let Ok(mut file) = std::fs::OpenOptions::new().create(true).append(true).open(out.join("dynamic.bin")) {
                let head: Vec<u8> = [0x52445042, self.frame, self.run.0 as u32, size as u32].iter().flat_map(|w| w.to_be_bytes()).collect();
                let _ = file.write_all(&head).and_then(|_| file.write_all(&bytes));
                self.saved_bytes += size;
            }
        }
        if size < 2384 {
            return;
        }
        let entry = self.runs.entry(format!("{scene} last={before_nothing}")).or_insert((0, 0));
        entry.0 += 1;
        let longer = size > entry.1;
        entry.1 = entry.1.max(size);
        let (times, longest) = *entry;
        if longer || times.is_power_of_two() {
            let (time, frame) = (testrig::ms_now(count(device)), self.frame);
            testrig::note(&format!("RDPRUN {scene}: {times} long runs, this one {size} bytes, longest {longest}, last before nothing {before_nothing}, frame {frame} at={time}"));
        }
    }

    fn is_freed(&self, start: usize, end: usize) -> bool {
        self.freed.get(start / 8..end.div_ceil(8)).is_some_and(|m| m.contains(&1))
    }

    fn who_freed(&self, start: usize, end: usize) -> String {
        self.freed_by
            .iter()
            .find(|(at, _)| (**at as usize) < end && **at as usize + self.live.get(at).copied().unwrap_or(0) as usize > start)
            .map_or(String::new(), |(at, by)| format!("freed {at:x} by {by}"))
    }

    fn is_target(&self, start: usize, end: usize) -> bool {
        self.targets.iter().any(|t| t.0 < end && t.1 > start)
    }

    fn add_use(&mut self, device: &device::Device, kind: Kind, start: usize, end: usize) {
        let size = device.rdram.mem.len();
        if end > size || start > end {
            self.say(device, &format!("OUTSIDE of the memory: {kind:?}"), format!("{start:x}-{end:x}"));
            return;
        }
        if self.is_freed(start, end) {
            let by = self.who_freed(start, end);
            self.say(device, &format!("FREED before it was sent: {kind:?}"), format!("{start:x}-{end:x} {by}"));
        }
        let hash = if kind == Kind::Target || (kind == Kind::Texture && self.is_target(start, end)) { 0 } else { hash(&device.rdram.mem[start..end]) };
        if kind != Kind::Commands && self.uses.iter().rev().take(64).any(|u| u.kind == kind && u.start == start && u.end == end) {
            return;
        }
        if kind == Kind::Commands {
            self.command_pages.resize(2048, 0);
            for page in start >> 12..=(end - 1) >> 12 {
                self.command_pages[page] = self.command_pages[page].saturating_add(1);
            }
        } else if kind == Kind::Texture {
            self.last_target = (0, 0);
        }
        self.uses.push(Use { kind, start, end, hash, count: count(device) });
    }

    fn command(&mut self, device: &device::Device, w: &[u64]) {
        let c = w[0];
        let bits = |low: u32, high: u32| ((c >> low) & ((1u64 << (high - low + 1)) - 1)) as usize;
        let op = bits(56, 61);
        let cycle = (self.modes >> 52) & 3;
        self.commands += 1;
        match self.run_ops.last_mut() {
            Some(last) if last.0 == op => last.1 += 1,
            _ => self.run_ops.push((op, 1)),
        }
        match op {
            0x00 | 0x31 => {}
            0x26 => self.memory_busy.fill(false),
            0x27 => self.pipe_busy = false,
            0x28 => self.tile_busy = [false; 8],
            0x29 => {
                self.memory_busy.fill(false);
                self.tile_busy = [false; 8];
                self.pipe_busy = false;
                self.ending = self.uses.len();
            }
            0x2D => {
                // SET_SCISSOR takes effect at once, also for what is still being drawn.
                if self.pipe_busy && cycle == 2 && bits(44, 55) != 0 {
                    let (_, scene) = testrig::place();
                    let dynamic = self.is_dynamic(device, self.run.0);
                    let detail = format!("x0 {} in {scene}, dynamic {dynamic}, {} bytes into its run, the last frame was {}", bits(44, 55) / 4, self.run_words.len() * 8, self.frame);
                    self.say(device, "HANG: scissor with a left edge while copy mode may still draw", detail);
                    let kind = format!("SCISSOR in {scene}, dynamic {dynamic}");
                    *self.ends.entry(kind).or_insert(0) += 1;
                }
                self.clip = (bits(44, 55) as i32, bits(32, 43) as i32, bits(12, 23) as i32, bits(0, 11) as i32);
            }
            0x2F => {
                self.check_pipe(device, op);
                self.modes = c;
            }
            0x3D => {
                self.tex = (bits(0, 25), bits(32, 41) + 1, bits(51, 52) as u32);
                if self.tex.0 % 8 != 0 {
                    self.say(device, "TEXTURE not at a multiple of 8", format!("{:x}", self.tex.0));
                }
            }
            0x3F => {
                self.check_pipe(device, op);
                self.col = (bits(0, 25), bits(32, 41) + 1, bits(51, 52) as u32);
                self.has_col = true;
                if self.col.0 % 64 != 0 {
                    self.say(device, "TARGET not at a multiple of 64", format!("{:x}", self.col.0));
                }
            }
            0x3E if bits(0, 25) % 64 != 0 => self.say(device, "DEPTH not at a multiple of 64", format!("{:x}", bits(0, 25))),
            0x35 | 0x32 => {
                let tile = bits(24, 26);
                self.check_tile(device, tile, op);
                if op == 0x35 {
                    self.tile_place[tile] = (bits(32, 40), bits(41, 49));
                }
            }
            0x34 | 0x33 | 0x30 => self.load(device, op, c),
            0x08..=0x0F | 0x24 | 0x25 | 0x36 => self.draw(device, op, w, cycle),
            0x37..=0x39 | 0x3B | 0x3C => self.check_pipe(device, op),
            0x2A..=0x2C | 0x2E | 0x3A | 0x3E => {}
            _ => self.say(device, &format!("UNKNOWN command {op:02x}"), format!("{c:016x}")),
        }
    }

    fn check_pipe(&mut self, device: &device::Device, op: usize) {
        if self.pipe_busy {
            self.say(device, &format!("SYNC_PIPE missing before {op:02x}"), String::new());
            self.pipe_busy = false;
        }
    }

    fn check_tile(&mut self, device: &device::Device, tile: usize, op: usize) {
        if self.tile_busy[tile] {
            self.say(device, &format!("SYNC_TILE missing before {op:02x}"), format!("texture {:x}", self.tex.0));
            self.tile_busy[tile] = false;
        }
    }

    fn load(&mut self, device: &device::Device, op: usize, c: u64) {
        let field = |low: u32| ((c >> low) & 0xFFF) as usize;
        let tile = ((c >> 24) & 7) as usize;
        let (s0, t0, s1, t1) = (field(44), field(32), field(12), field(0));
        let (address, width, size) = self.tex;
        let bytes = |texels: usize| (texels << size) / 2;
        if op == 0x34 {
            self.check_tile(device, tile, op);
        }
        let (start, row, rows) = match op {
            0x34 => (address + bytes((t0 / 4) * width + s0 / 4), bytes((s1 / 4 + 1).saturating_sub(s0 / 4)), (t1 / 4 + 1).saturating_sub(t0 / 4)),
            0x33 => (address + bytes(t0 * width + s0), bytes((s1 + 1).saturating_sub(s0)), 1),
            _ => (address + (s0 / 4) * 2, (s1 / 4 + 1).saturating_sub(s0 / 4) * 2, 1),
        };
        if row == 0 || rows == 0 || s1 < s0 || t1 < t0 && op == 0x34 {
            self.say(device, &format!("EMPTY load {op:02x}"), format!("{c:016x}"));
            return;
        }
        if size == 0 && op != 0x33 {
            self.say(device, "HANG: load from a texture with 4 bits", format!("{c:016x}"));
        }
        if size != 0 && op != 0x30 && address % 16 != 0 && address % 16 < 8 && row >= 58 {
            self.say(device, "HANG: load from a misaligned texture", format!("{address:x}"));
        }
        let (place, line) = self.tile_place[tile];
        let words = match op {
            0x34 => line * rows,
            0x33 => row.div_ceil(8),
            _ => row / 2,
        };
        if place + words > 512 {
            self.say(device, &format!("TOO MUCH for the texture memory {op:02x}"), format!("{place}+{words} words"));
        }
        let place = place..(place + words).min(512);
        if place.start < place.end && self.memory_busy[place].contains(&true) {
            self.say(device, &format!("SYNC_LOAD missing before {op:02x}"), format!("texture {address:x}"));
            self.memory_busy.fill(false);
        }
        self.tile_busy[tile] = true;
        self.tile_lines[tile] = rows;
        let end = start + bytes((rows - 1) * width) + row;
        self.add_use(device, Kind::Texture, start, end);
    }

    fn draw(&mut self, device: &device::Device, op: usize, w: &[u64], cycle: u64) {
        let rectangle = op >= 0x24;
        let textured = op == 0x24 || op == 0x25 || (op < 0x10 && op & 2 != 0);
        self.pipe_busy = true;
        if !self.has_col {
            self.say(device, "HANG: no target", String::new());
        }
        if cycle == 2 && self.clip.0 != 0 {
            self.say(device, "HANG: scissor in copy mode does not begin at 0", format!("{:?} {:016x}", self.clip, w[0]));
        }
        if cycle == 2 && self.col.2 == 3 {
            self.say(device, "HANG: copy mode with 32 bits", String::new());
        }
        if cycle == 3 && self.col.2 == 0 {
            self.say(device, "HANG: fill mode with 4 bits", String::new());
        }
        // image_read, z_compare, z_update without primitive depth
        if cycle == 3 && (self.modes & (1 << 6 | 1 << 4) != 0 || self.modes & (1 << 5) != 0 && self.modes & (1 << 2) == 0) {
            self.say(device, "HANG: fill mode reads the target or uses depth", format!("{:016x}", self.modes));
        }
        if cycle >= 2 && !rectangle {
            self.say(device, "HANG: triangle in fill or copy mode", format!("mode {cycle} {:016x}", w[0]));
        }
        if cycle == 3 && textured {
            self.say(device, "HANG: texture in fill mode", format!("{:016x}", w[0]));
        }
        if cycle == 2 && op == 0x36 {
            self.say(device, "FILL_RECTANGLE in copy mode", format!("{:016x}", w[0]));
        }
        if self.clip.2 <= self.clip.0 || self.clip.3 <= self.clip.1 {
            self.say(device, "EMPTY scissor", format!("{:?}", self.clip));
        }
        if rectangle {
            let field = |low: u32| ((w[0] >> low) & 0xFFF) as i32;
            let (x1, y1, x0, y0) = (field(44), field(32), field(12), field(0));
            if x1 < x0 || y1 < y0 {
                self.say(device, &format!("BACKWARDS rectangle {op:02x}"), format!("{x0},{y0} {x1},{y1} mode {cycle}"));
            }
            if cycle == 2 && textured && (w[1] >> 16) & 0xFFFF != 4 << 10 {
                self.say(device, "copy mode with another step", format!("{:016x} {:016x}", w[0], w[1]));
            }
        }
        if textured {
            let tile = ((w[0] >> if rectangle { 24 } else { 48 }) & 7) as usize;
            for i in 0..if cycle == 1 { 2 } else { 1 } {
                let tile = (tile + i) & 7;
                self.tile_busy[tile] = true;
                let (place, line) = self.tile_place[tile];
                let end = (place + line * self.tile_lines[tile].max(1)).min(512);
                self.memory_busy[place.min(end)..end].fill(true);
            }
            if self.modes >> 47 & 1 != 0 {
                self.memory_busy[256..].fill(true);
            }
        }
        let col = self.col;
        let bytes = |pixels: usize| (pixels << col.2) / 2;
        let last = (self.clip.3.max(0) as usize).div_ceil(4);
        let first = self.clip.1.max(0) as usize / 4;
        if self.clip.2.max(0) as usize > self.col.1 * 4 {
            self.say(device, "SCISSOR wider than the target", format!("{:?} width {}", self.clip, self.col.1));
        }
        let (start, end) = (self.col.0 + bytes(first * self.col.1), self.col.0 + bytes(last * self.col.1));
        if start < end && self.last_target != (start, end) {
            self.last_target = (start, end);
            self.uses.retain(|u| u.kind != Kind::Texture || u.start >= end || u.end <= start || u.hash == 0);
            if !self.targets.iter_mut().any(|t| { let same = t.0 == start && t.1 == end; if same { t.2 = self.frame; } same }) {
                self.targets.push((start, end, self.frame));
            }
            self.add_use(device, Kind::Target, start, end);
        }
    }
}

/// The RDP gets new commands.
pub fn list(device: &device::Device, start: u32, end: u32) {
    let mut check = STATE.lock().unwrap();
    let (start, end) = (start as usize, end as usize);
    if start == end || !check.is_on(device) {
        return;
    }
    check.lists += 1;
    check.memory_busy.resize(512, false);
    // The RSP can also send commands from its own memory, which it waits for before it writes there again.
    let own = device.rdp.regs_dpc[device::rdp::DPC_STATUS_REG] & 1 != 0;
    let memory: &[u8] = if own { &device.rsp.mem[..0x1000] } else { &device.rdram.mem };
    let (start, end) = if own { (start & 0xfff, (start & 0xfff) + end - start) } else { (start, end) };
    if end < start || end > memory.len() || end - start > 0x100000 {
        let last = check.last_end;
        check.say(device, "BAD list", format!("{start:x}-{end:x}, the last one ended at {last:x}"));
        return;
    }
    check.last_end = end;
    if own {
        check.run = (0, 0);
    } else if start != check.run.1 {
        let half = |at: usize| u32::from_ne_bytes(device.rdram.mem[at..at + 4].try_into().unwrap());
        // canvas.c sends this at the end of every frame.
        if end - start == 16 && (0..4).all(|i| half(start + i * 4) == if i % 2 == 0 { 0xC0000000 } else { 0 }) {
            check.before_nothing(device);
        }
        check.save_run(device, end - start == 16);
        check.run = (start, end);
        check.run_ops.clear();
        check.run_words.clear();
    }
    if !own {
        check.run.1 = end;
        check.add_use(device, Kind::Commands, start, end);
    }
    let mut words = std::mem::take(&mut check.partial);
    for i in (start..end).step_by(8) {
        let half = |at: usize| {
            let word: [u8; 4] = memory[at..at + 4].try_into().unwrap();
            (if own { u32::from_be_bytes(word) } else { u32::from_ne_bytes(word) }) as u64
        };
        words.push(half(i) << 32 | half(i + 4));
    }
    let new = words.len() - (end - start) / 8;
    check.run_words.extend_from_slice(&words[new..]);
    let mut at = 0;
    let mut told = false;
    while at < words.len() {
        let length = LENGTHS[(words[at] >> 56 & 63) as usize];
        if at + length > words.len() {
            break;
        }
        let op = words[at] >> 56 & 63;
        if let Some(since) = check.syncing.filter(|_| !told) {
            told = true;
            let detail = format!("{start:x}-{end:x}, op {op:x} at {at}, SYNC_FULL at {}", testrig::ms_now(since));
            check.say(device, "HANG: commands behind a SYNC_FULL that isn't done", detail);
        }
        check.command(device, &words[at..at + length]);
        if op == 0x29 {
            check.syncing = Some(count(device));
        }
        at += length;
    }
    check.partial = words.split_off(at);
}

/// The RDP is done with a frame, so everything it was sent before is no longer in use.
pub fn done(device: &device::Device) {
    let mut check = STATE.lock().unwrap();
    check.syncing = None;
    if !check.is_on(device) {
        return;
    }
    let ending = check.ending.min(check.uses.len());
    let rest = check.uses.split_off(ending);
    let uses = std::mem::replace(&mut check.uses, rest);
    check.ending = 0;
    check.last_target = (0, 0);
    check.command_pages.fill(0);
    let left: Vec<_> = check.uses.iter().filter(|u| u.kind == Kind::Commands).map(|u| (u.start, u.end)).collect();
    for (start, end) in left {
        for page in start >> 12..=(end - 1) >> 12 {
            check.command_pages[page] += 1;
        }
    }
    for u in &uses {
        if u.hash != 0 && hash(&device.rdram.mem[u.start..u.end]) != u.hash {
            let detail = format!("{:x}-{:x} sent at {}", u.start, u.end, testrig::ms_now(u.count));
            check.say(device, &format!("CHANGED while the RDP could still read it: {:?}", u.kind), detail);
        }
    }
    check.frame += 1;
    let frame = check.frame;
    check.targets.retain(|t| frame - t.2 < 16);
    if frame == 100 || frame % 500 == 0 {
        let mut scissors: Vec<_> = check.ends.iter().filter(|(k, _)| k.starts_with("SCISSOR")).map(|(k, n)| format!("{k}: {n}")).collect();
        scissors.sort();
        testrig::note(&format!("RDPSCISSOR {}", scissors.join(" | ")));
        testrig::note(&format!("RDPCHECK on: {frame} frames, {} lists, {} commands, heap {}", check.lists, check.commands, !check.freed.is_empty()));
    }
}

/// The RSP writes some RDP commands itself, into memory that the RDP is done with.
pub fn rsp_wrote(device: &device::Device, start: u32, length: u32) {
    let mut check = STATE.lock().unwrap();
    let (start, end) = (start as usize, (start + length) as usize);
    if check.command_pages.get(start >> 12..=(end - 1) >> 12).is_some_and(|p| p.iter().any(|n| *n > 0)) {
        for u in check.uses.iter_mut().filter(|u| u.start < end && u.end > start) {
            u.hash = 0;
        }
    }
    if check.is_freed(start, end) && check.is_on(device) {
        let by = check.who_freed(start, end);
        check.say(device, "RSP WRITES to freed memory", format!("{start:x}-{end:x} {by}"));
    }
}

pub fn rsp_reads(device: &device::Device, start: u32) {
    let mut check = STATE.lock().unwrap();
    let start = start as usize;
    if check.is_freed(start, start + 8) && check.is_on(device) {
        let by = check.who_freed(start, start + 8);
        check.say(device, "RSP READS freed memory", format!("{start:x} {by}"));
    }
}

/// Called before the first instruction of the functions in RIG_HEAP, and at the return addresses.
pub fn heap(device: &device::Device, which: usize) {
    let mut check = STATE.lock().unwrap();
    if !check.is_on(device) {
        return;
    }
    if check.freed.is_empty() {
        check.freed = vec![0; device.rdram.mem.len() / 8];
    }
    let gpr = |i: usize| device.cpu.gpr[i] as u32;
    if which == 1 {
        let at = gpr(5) & 0x1FFFFFFF;
        if at == 0 {
            return;
        }
        // The size is in front of it, with flags in the lowest bits. It counts the size itself too.
        let size = (peek(device, gpr(5) - 4) & !7).saturating_sub(8);
        check.live.insert(at, size);
        let (start, end) = (at as usize, (at + size) as usize);
        let busy: Vec<String> = check
            .uses
            .iter()
            .filter(|u| u.start < end && u.end > start)
            .map(|u| format!("{:?} {:x}-{:x} sent at {}", u.kind, u.start, u.end, testrig::ms_now(u.count)))
            .collect();
        let by = callers(device);
        if let Some(first) = busy.first() {
            let what = format!("FREED while the RDP could still use it: {}", first.split(' ').next().unwrap());
            check.say(device, &what, format!("{at:x}+{size:x} {first} and {} more, by {by}", busy.len() - 1));
        }
        if end / 8 > check.freed.len() || end < start {
            check.say(device, "BROKEN heap", format!("{at:x}+{size:x} by {by}"));
            return;
        }
        check.freed[start / 8..end / 8].fill(1);
        check.freed_by.insert(at, by);
        return;
    }
    let size = if which == 3 { gpr(6) } else if which == 2 { gpr(6) } else { gpr(5) };
    check.calls.push(Call { back: gpr(31), stack: gpr(29), size });
    if check.calls.len() > 64 {
        check.calls.remove(0);
    }
    RETURNS.store(true, std::sync::atomic::Ordering::Relaxed);
}

pub static RETURNS: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

pub fn heap_return(device: &device::Device, pc: u32) {
    let mut check = STATE.lock().unwrap();
    let stack = device.cpu.gpr[29] as u32;
    let Some(i) = check.calls.iter().rposition(|c| c.back == pc && c.stack == stack) else { return };
    let size = check.calls[i].size.next_multiple_of(8);
    check.calls.truncate(i);
    RETURNS.store(!check.calls.is_empty(), std::sync::atomic::Ordering::Relaxed);
    let at = device.cpu.gpr[2] as u32 & 0x1FFFFFFF;
    let end = (at + size) as usize / 8;
    if at == 0 || end > check.freed.len() {
        return;
    }
    check.freed[at as usize / 8..end].fill(0);
    check.freed_by.retain(|other, _| *other >= at + size || *other < at);
    check.live.insert(at, size);
}
