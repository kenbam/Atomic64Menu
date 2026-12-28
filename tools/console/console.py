#!/usr/bin/env python3
"""Test the menu on a console with an SC64 on USB. Needs a build with FEATURE_PERF_TRACE.

console.py test ROM SCRIPT OUT_DIR    start a build, run a script, write log.txt and the pictures
console.py run SCRIPT OUT_DIR         the same with the build that runs already
console.py boot ROM

SC64_DEPLOYER is the path of sc64deployer. CONSOLE_POWER is a command that turns the power of the
console on or off, with {} in place of ON or OFF.

The build does not write to the SD card, so a test can't change the owner's files. CARD_WRITES=1 allows it.
"""
import os
import re
import subprocess
import sys
import tempfile
import threading
import time

DEPLOYER = os.environ.get("SC64_DEPLOYER", "sc64deployer")
SHOWN = re.compile(r"SEG|TOTAL|REMOTE|SHOT|HEAP|PAD |xception|ssert|rror|creenshot")
STEPS_AT_ONCE = 100
MARK_OFFSET = 0x3FFFF0      # As in sector_cache.c
STICK_CENTER = 20           # A worn stick rests a bit away from 0


def power(state):
    subprocess.run(os.environ["CONSOLE_POWER"].replace("{}", state), shell=True, check=True)


def mark_read_only(rom, marked):
    with open(rom, "rb") as source, open(marked, "wb") as target:
        target.write(source.read(MARK_OFFSET).ljust(MARK_OFFSET, b"\0") + b"READONLY" + bytes(8))
    return marked


def was_stopped():
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "mark")
        subprocess.run([DEPLOYER, "dump", hex(MARK_OFFSET + 8), "4", path], check=True)
        with open(path, "rb") as file:
            return file.read() == b"STOP"


def boot(rom):
    """The SC64 runs on USB power, so it can be filled while the console is off."""
    power("OFF")
    time.sleep(4)
    with tempfile.TemporaryDirectory() as folder:
        if not os.environ.get("CARD_WRITES"):
            rom = mark_read_only(rom, os.path.join(folder, "menu.n64"))
        subprocess.run([DEPLOYER, "upload", "--save-type", "none", rom], check=True)
    power("ON")
    time.sleep(12)


def read_script(path):
    steps, loops = [], []
    for line in open(path):
        line = line.split("#")[0].strip()
        if line.startswith("repeat"):
            loops.append((len(steps), int(line.split()[1])))
        elif line == "end":
            start, times = loops.pop()
            steps += steps[start:] * (times - 1)
        elif line == "quit":
            break
        elif line:
            steps.append(line)
    return steps


def find_real_input(log):
    """The first sign that somebody used a controller during the test, or None."""
    for line in open(log, encoding="utf8"):
        pad = re.search(r"PAD \d buttons (\w+) at \d+ ms, stick (\d+) (\d+)", line)
        if pad and (int(pad[1], 16) or max(int(pad[2]), int(pad[3])) >= STICK_CENTER):
            return pad[0]
    return None


def count_gaps(log):
    """The menu counts them from boot. An older build has no TOTAL line, only HEAP lines every five seconds."""
    return max([int(n) for n in re.findall(r"(?:TOTAL|HEAP .*) underruns=(\d+)", log)], default=0)


def run(script, out, timeout=120):
    os.makedirs(out, exist_ok=True)
    console = subprocess.Popen([DEPLOYER, "debug", "--isv", "0x03FF0000", "--no-writeback"], cwd=out,
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               text=True, encoding="utf8", errors="replace", bufsize=1)
    done, locked = threading.Event(), threading.Event()

    def read():
        with open(os.path.join(out, "log.txt"), "w", encoding="utf8") as log:
            for line in console.stdout:
                log.write(f"{time.time():.2f} {line}")
                log.flush()
                if SHOWN.search(line):
                    print(line.rstrip()[:220], flush=True)
                if "CARD locked" in line:
                    locked.set()
                if "REMOTE done" in line:
                    done.set()

    threading.Thread(target=read, daemon=True).start()
    time.sleep(2)
    steps = read_script(script)
    try:
        if not os.environ.get("CARD_WRITES"):
            console.stdin.write("step lock\n")
            done.wait(timeout)
            if not locked.is_set():
                sys.exit("This build could change the card. Build it from a newer version, or set CARD_WRITES=1.")
        for i in range(0, len(steps), STEPS_AT_ONCE):
            done.clear()
            for step in steps[i:i + STEPS_AT_ONCE]:
                console.stdin.write(f"step {step}\n")
                time.sleep(0.03)
            if not done.wait(timeout):
                console.terminate()     # Frees the USB port
                console.wait()
                sys.exit("The test stopped before a game would start" if was_stopped() else "The console does not answer")
        time.sleep(1)
    finally:
        console.terminate()
        console.wait()
    with open(os.path.join(out, "log.txt"), encoding="utf8") as log:
        text = log.read()
    wrong_page = next((line for line in text.splitlines() if "NOT VALID" in line), None)
    if wrong_page:
        print(wrong_page.rstrip())
        sys.exit(3)
    used = find_real_input(os.path.join(out, "log.txt"))
    if used:
        with open(os.path.join(out, "log.txt"), "a", encoding="utf8") as log:
            log.write(f"NOT VALID {used}\n")
        print(f"NOT VALID, a real controller was used: {used}")
        sys.exit(3)
    gaps = count_gaps(text)
    if gaps:
        print(f"The music stopped {gaps} times")
        sys.exit(4)


if __name__ == "__main__":
    command, args = (sys.argv[1:2] or [""])[0], sys.argv[2:]
    if command in ("test", "boot") and args:
        boot(args.pop(0))
    if command in ("test", "run") and len(args) == 2:
        run(*args)
    elif command != "boot":
        sys.exit(__doc__)
