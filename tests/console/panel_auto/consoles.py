"""The N64 with the SC64, and the emulator with the same commands."""
import os
import re
import subprocess
import time

from plan import CART_FILE_SIZE

HERE = os.path.dirname(os.path.abspath(__file__))


class Console:
    """Needs SC64_DEPLOYER and CONSOLE_POWER like tools/console/console.py. Writes only the SDRAM of the SC64: the file is too small
    for the part that goes to its flash."""
    slowness = 1

    def __init__(self, out):
        self.out = out
        self.deployer, self.power_command = (os.environ.get(name) for name in ('SC64_DEPLOYER', 'CONSOLE_POWER'))
        if not self.deployer or '{}' not in (self.power_command or ''):
            raise SystemExit('Set SC64_DEPLOYER and CONSOLE_POWER, see .claude/skills/console-test')

    def power(self, state):
        subprocess.run(self.power_command.replace('{}', state), shell=True, check=True)

    def deploy(self, *arguments):
        subprocess.run([self.deployer, *arguments], check=True, stdout=subprocess.DEVNULL, timeout=120)

    def start(self, cart_file, from_card=True):
        """The console is off. The bootloader loads the menu from the SD card, or starts what is in the memory."""
        if os.path.getsize(cart_file) > CART_FILE_SIZE:
            raise SystemExit('This file would go to the flash of the SC64')
        self.deploy('upload', '--save-type', 'none', cart_file)
        if from_card:
            self.deploy('reset')

    def switch_on(self):
        self.power('ON')

    def stop(self):
        self.power('OFF')
        time.sleep(10)

    def go_home(self):
        self.deploy('reset')

    def get_gaps(self, session):
        return []       # Only the emulator has a list

    def get_settings_used(self):
        return None     # Only the emulator sees the commands

    def read(self, address, size):
        path = os.path.join(self.out, 'read.bin')
        self.deploy('dump', hex(address), str(size), path)
        with open(path, 'rb') as f:
            return f.read()


class Emulator:
    slowness = 12       # On a busy machine

    def __init__(self, out, menu, card):
        self.out, self.menu, self.card = out, menu, card
        self.changes = os.path.join(out, 'card.state')
        self.sessions = 0
        self.process = None

    def start(self, cart_file, from_card=True):
        self.cart_file = cart_file

    def switch_on(self):
        self.sessions += 1
        self.folder = os.path.join(self.out, f'emulator-{self.sessions}')
        os.makedirs(self.folder, exist_ok=True)
        script = os.path.join(self.out, 'keys.txt')
        with open(script, 'w') as f:
            f.write('draw 1\nwait 99999999\nquit\n')
        run = os.environ.get('RIG_RUN') or os.path.join(HERE, '../../../tools/emulator/run.sh')
        environment = dict(os.environ, RIG_TIMEOUT='3300', RIG_RENDER_THREADS='4', RIG_NO_PNG='1')
        self.log = open(os.path.join(self.folder, 'run.txt'), 'w')
        self.process = subprocess.Popen(
            ['bash', run, self.cart_file, self.card, script, self.folder, 'RIG_REAL_MEMSIZE=1', 'RIG_SD_READ_US=1', 'RIG_SD_READ_SECTOR_NS=0',
             f'RIG_MENU={self.menu}', f'RIG_CARD_STATE={self.changes}'], env=environment, stdout=self.log, stderr=self.log)

    def go_home(self):
        pass

    def get_settings_used(self):
        """Lines of all sessions that touch the counter of the play time. The log ends with the emulator."""
        lines = []
        for i in range(1, self.sessions + 1):
            with open(os.path.join(self.out, f'emulator-{i}', 'events.log'), encoding='utf8', errors='replace') as f:
                lines += [line.strip() for line in f if line.startswith('SC64 setting ')]
        return lines

    def get_gaps(self, session):
        """Seconds and gaps in the sound, for each time a game went on. The log ends with the emulator."""
        stretches, now = [], 0.0
        with open(os.path.join(self.out, f'emulator-{session}', 'events.log'), encoding='utf8', errors='replace') as f:
            for line in f:
                time_of = re.match(r'(?:GAP at=|WATCHLO )([\d.]+)', line)
                now = float(time_of[1]) / 1000 if time_of else now
                if line.startswith('PANEL changed'):
                    stretches.append([now, now, 0])
                elif stretches:
                    stretches[-1][1] = now
                    stretches[-1][2] += line.startswith('GAP ')
        return [(end - start, gaps) for start, end, gaps in stretches]

    def request(self, text):
        path = os.path.join(self.folder, 'request')
        with open(path + '.new', 'w') as f:
            f.write(text)
        os.rename(path + '.new', path)
        while os.path.exists(path):
            if self.process.poll() is not None:
                return False
            time.sleep(0.02)
        return True

    def stop(self):
        if not self.process:
            return
        self.request('quit')
        code = self.process.wait()
        self.process = None
        self.log.close()
        if code:
            with open(self.log.name) as f:
                print(f'    The emulator ended with {code}:', f.read()[-600:].strip().replace('\n', '\n    '))

    def read(self, address, size):
        path = os.path.join(self.folder, 'answer')
        if not self.request(f'read {address:x} {size:x} answer'):
            raise SystemExit('The emulator is gone')
        with open(path, 'rb') as f:
            return f.read()
