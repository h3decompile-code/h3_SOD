# A walk through the game's screens for looking at them: h3_game is started hidden (Idle priority, no sound) with HD Mod and
# SoD_SP as shipped, driven through its control pipe (docs: src/app/control/api.cpp), and every screen it comes to is saved as a PNG.
# Windows without a picture test, and the way the screens stand together, are looked at by eye this way.
#
#   python -I tools/scripts/screen_tour.py --game build/x64/src/h3_game.exe --out build/shots/tour [--size 1707x1067] [--depth 32] [--parts menu,world,town,battle]
#
# The game's data: H3_ORIGINAL_DIR and H3_GOG_EXE, else the main checkout's.
import argparse
import json
import os
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))).replace('\\', '/')
IDLE, HIDDEN = 0x40, 0x08000000


def main_checkout():
    common = subprocess.run(['git', '-C', ROOT, 'rev-parse', '--path-format=absolute', '--git-common-dir'],
                            capture_output=True, text=True, check=True).stdout.strip()
    return os.path.dirname(common).replace('\\', '/')


class Game:
    def __init__(self, exe, out, size, depth, mapname, ini):
        data = main_checkout()
        original = os.environ.get('H3_ORIGINAL_DIR', data + '/Original')
        image = os.environ.get('H3_GOG_EXE', data + '/Reference/GOG_Complete/Heroes3_GOG_Complete.exe')
        self.out, self.size, self.count, self.log = out, size, 0, out + '/user/game.log'
        user = out + '/user'
        shutil.rmtree(user, ignore_errors=True)
        for d in ('H3SOD_Data', 'Mods', 'maps'):
            os.makedirs(user + '/' + d)
        found = [os.path.join(d, mapname) for d, _, files in os.walk(original + '/Maps') if mapname in files]
        if not found:
            sys.exit('no map ' + mapname)
        shutil.copy(found[0], user + '/maps/')
        with open(user + '/H3SOD_Data/h3_mod.ini', 'w', newline='\n') as f:
            for mod in ('hd', 'sodsp'):
                f.write('[Mod.%s]\nEnabled=1\nPreset=%s\nValues=all\n[Mod.%s.Rules]\nPreset=%s\nValues=all\n' % ((mod,) * 4))
                if mod == 'hd':
                    f.write('Custom=1\nquickCombat=0\n' + ini)
        pipe = 'h3_tour_%d' % os.getpid()
        env = dict(os.environ, H3_AV_MUTE='1')
        self.process = subprocess.Popen(
            [exe, '--game', original, '--exe', image, '--user', user, '--mods', user + '/Mods', '--maps', user + '/maps', '--map', mapname,
             '--hidden', '--nosound', '--seed', '1234', '--log', self.log, '--resolution', '%dx%d' % size, '--color-depth', depth, '--time-limit', '3000000',
             '--control', pipe], env=env, creationflags=IDLE | HIDDEN)
        end = time.time() + 300
        while True:
            try:
                self.pipe = open('\\\\.\\pipe\\' + pipe, 'r+b', buffering=0)
                break
            except OSError:
                if time.time() > end or self.process.poll() is not None:
                    sys.exit('the game did not start, see ' + self.log)
                time.sleep(0.3)
        self.id, self.rest = 0, b''

    def call(self, method, **params):
        self.id += 1
        self.pipe.write((json.dumps({'id': self.id, 'method': method, 'params': params}) + '\n').encode())
        while b'\n' not in self.rest:
            self.rest += self.pipe.read(65536)
        line, self.rest = self.rest.split(b'\n', 1)
        r = json.loads(line)
        if 'error' in r:
            print('  %s: %s' % (method, r['error']))
        return r.get('result', {})

    def state(self):
        s = self.call('ui.screen')
        top = s['windows'][-1]['class'].split(':')[-1] if s.get('windows') else ''
        return s.get('screen'), top, s.get('waitingForInput') and not s.get('inputQueued')

    def settle(self, seconds=20):
        """Until the game waits for input and stays in one state."""
        end, last = time.time() + seconds, None
        while time.time() < end:
            now = self.state()
            if now[2] and now == last:
                return now
            last = now
            time.sleep(0.25)
        return self.state()

    def until(self, *tops, seconds=60):
        end = time.time() + seconds
        while time.time() < end:
            now = self.settle(5)
            if now[1] in tops:
                return True
        print('  waited for %s, there is %s' % (tops, self.state()))
        return False

    def key(self, *keys):
        for k in keys:
            self.call('input.key', key=k)
        return self.settle()

    def click(self, x, y, canvas=True, button='left', press='click'):
        """canvas: from the corner of the centred 800x600; else on the screen."""
        dx, dy = ((self.size[0] - 800) // 2, (self.size[1] - 600) // 2) if canvas else (0, 0)
        self.call('input.click', x=x + dx, y=y + dy, button=button, press=press)
        return self.settle()

    def move(self, x, y, canvas=True):
        dx, dy = ((self.size[0] - 800) // 2, (self.size[1] - 600) // 2) if canvas else (0, 0)
        self.call('input.move', x=x + dx, y=y + dy)
        return self.settle()

    def shot(self, name):
        self.count += 1
        path = '%s/%02d_%s.png' % (self.out, self.count, name)
        self.call('ui.screenshot', path=path)
        print('  %-28s %s' % (name, self.state()[:2]), flush=True)

    def held(self, name, x, y, canvas=False):
        self.move(x, y, canvas)
        self.click(x, y, canvas, 'right', 'down')
        time.sleep(1.5)
        self.shot(name)
        self.click(x, y, canvas, 'right', 'up')

    def close(self):
        self.call('app.quit')
        try:
            self.process.wait(30)
        except subprocess.TimeoutExpired:
            self.process.kill()
        with open(self.log, encoding='utf-8', errors='replace') as f:
            bad = [s for s in f if 'crash' in s or 'not reproduced' in s]
        print('log: %s' % (''.join(bad) if bad else 'no crash, no refusal'))


def menu(g):
    g.until('MainMenu')
    g.shot('main_menu')
    g.key('f5')
    g.shot('menu_system_options')
    g.key('esc')
    g.click(620, 325)  # High Scores
    if g.state()[1] != 'MainMenu':
        g.shot('high_scores')
        g.key('esc')
    g.until('MainMenu')


def begin(g):
    g.until('MainMenu')
    g.click(620, 70)
    g.until('GameTypeWindow')
    g.shot('game_type')
    g.click(650, 70)
    g.settle()
    g.shot('scenarios')
    g.click(495, 553)
    for _ in range(12):
        screen, top, _ = g.settle(60)
        if screen == 'adventure' and top == 'AdvWindow':
            return True
        if screen == 'adventure':
            g.shot('message')
            g.key('enter')
    return False


def world(g):
    w, h = g.size
    g.shot('map')
    g.key('f5')
    g.shot('hd_menu')
    g.key('esc')
    if g.state()[1] != 'AdvWindow':
        g.click(5, 5, False, 'right')
    for key, name in (('a', 'adventure_options'), ('o', 'system_options'), ('k', 'kingdom_overview'), ('q', 'quest_log'),
                      ('h', 'hero_screen'), ('c', 'spell_book'), ('i', 'scenario_info'), ('p', 'puzzle'), ('v', 'view_world'), ('g', 'thieves_guild'),
                      ('b', 'marketplace'), ('f12', 'sodsp_options')):
        g.key(key)
        if g.state()[1] == 'AdvWindow':
            print('  %s: nothing opened' % name)
            continue
        g.shot(name)
        for _ in range(4):
            if g.state()[1] == 'AdvWindow':
                break
            g.key('enter' if g.state()[1] == 'SodSpOptionsWindow' else 'esc')
    g.key('h')  # the hero in the middle
    hero = (8 + (w - 208) // 32 // 2 * 32 + 16, 8 + (h - 56) // 32 // 2 * 32 + 16)
    g.held('hero_quick_view', *hero)
    g.held('object_quick_view', hero[0] + 64, hero[1] - 96)
    g.held('town_list_quick_view', w - 30, 215)
    for k in ('up',) * 3 + ('left',) * 3:
        g.key(k)
    g.shot('map_scrolled')


def town(g):
    w, _ = g.size
    g.click(w - 30, 215, False)
    g.click(w - 30, 215, False)
    if not g.until('TownScreenWindow', seconds=30):
        return
    g.shot('town')
    for x, y, name in ((80, 415, 'hall'), (60, 480, 'town_low_left'), (122, 415, 'fort')):
        g.click(x, y)
        if g.state()[1] != 'TownScreenWindow':
            g.shot(name)
            g.key('esc')
    g.key('esc')
    g.until('AdvWindow')


def battle(g):
    w, h = g.size
    hero = (8 + (w - 208) // 32 // 2 * 32 + 16, 8 + (h - 56) // 32 // 2 * 32 + 16)
    g.key('h')  # the hero in the middle
    for _ in range(4):
        g.click(hero[0] + 64, hero[1] - 96, False)
        screen, top, _ = g.settle(30)
        if top == 'DialogBox':
            g.key('enter')
            screen, top, _ = g.settle(30)
        if screen == 'battle':
            break
    if not g.until('CombatWindow'):
        return
    g.shot('battle')
    bx, by = (w - 800) // 2, (h - 600) // 2 - 20
    g.move(400, 300)
    g.shot('battle_hover')
    g.key('h')
    g.shot('battle_log')
    g.key('esc')
    g.click(bx - 30, by + 60, False)  # an empty slot of SoD_SP's quick spells: the choice opens at the pointer
    g.shot('quick_spells')
    if g.state()[1] != 'CombatWindow':
        g.key('esc')
    g.key('o')
    g.shot('battle_options')
    if g.state()[1] != 'CombatWindow':
        g.key('esc')
    g.key('c')
    g.shot('battle_spell_book')
    if g.state()[1] != 'CombatWindow':
        g.key('esc')
    g.key('d')
    g.shot('battle_second_stack')
    g.key('a')  # auto combat to the end
    if g.until('CombatResultsWindow', seconds=400):
        g.shot('battle_results')
        g.key('enter')
        g.settle()
        g.shot('after_battle')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--game', default=ROOT + '/build/x64/src/h3_game.exe')
    a.add_argument('--out', default=ROOT + '/build/shots/tour')
    a.add_argument('--size', default='1707x1067')
    a.add_argument('--depth', default='32', choices=('16', '32'))
    a.add_argument('--map', default='Hatchet Axe and Saw.h3m')
    a.add_argument('--parts', default='menu,world,town,battle')
    a.add_argument('--ini', default='', help='rows of [Mod.hd.Rules], separated by commas')
    o = a.parse_args()
    out = os.path.abspath(o.out).replace('\\', '/')
    os.makedirs(out, exist_ok=True)
    g = Game(os.path.abspath(o.game), out, tuple(map(int, o.size.split('x'))), o.depth, o.map, ''.join(r + '\n' for r in o.ini.split(',') if r))
    try:
        parts = o.parts.split(',')
        if 'menu' in parts:
            menu(g)
        rest = [p for p in parts if p != 'menu']
        if rest and begin(g):
            for p in rest:
                {'world': world, 'town': town, 'battle': battle}[p](g)
    finally:
        g.close()
    return 0


if __name__ == '__main__':
    sys.exit(main())
