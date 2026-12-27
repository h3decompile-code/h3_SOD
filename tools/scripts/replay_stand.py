"""The game folder of the original's side of a recording's repeat (re/notes/paragon-replay.md).

python -I tools/scripts/replay_stand.py <hd copy> <game folder> <out> [--size 800x600] [--packs "A,B,C"]
    hd copy:     Reference/HD_Stand/game (the mods' DLLs and _HD3_Data; only read)
    game folder: the installed game (Data is copied from it; only read)
    out:         the new folder; the game runs there and writes its settings and saves there

Everything is copied, nothing linked: a write of the game can never reach the sources.
"""
import argparse, os, re, shutil

p = argparse.ArgumentParser()
p.add_argument('hd'); p.add_argument('game'); p.add_argument('out')
p.add_argument('--size', default='800x600')
p.add_argument('--packs', default='ExchangeHeroesCastle,MegaPack_Rus 1.2,SoD_SP')
a = p.parse_args()

os.makedirs(a.out, exist_ok=True)
for name in os.listdir(a.hd):
    s, d = os.path.join(a.hd, name), os.path.join(a.out, name)
    if name.lower().startswith('patcher_x86 ') or name == 'HD_CRASH_LOG.TXT':
        continue
    if os.path.isdir(s):
        shutil.copytree(s, d, dirs_exist_ok=True)
    else:
        shutil.copy2(s, d)
data = os.path.join(a.out, 'Data')
os.makedirs(data, exist_ok=True)
for name in os.listdir(os.path.join(a.game, 'Data')):
    s, d = os.path.join(a.game, 'Data', name), os.path.join(data, name)
    if os.path.isfile(s) and not (os.path.exists(d) and os.path.getsize(d) == os.path.getsize(s)):
        shutil.copy2(s, d)
for name in ('Maps', 'games', 'random_maps', 'MP3'):
    os.makedirs(os.path.join(a.out, name), exist_ok=True)

# The settings: the shipped ones but for what the run needs (no intro, a hidden window, no sound, no update check).
ini = os.path.join(a.out, '_HD3_Data', 'Settings', 'sod.ini')
text = open(ini, 'rb').read().split(b'\0')[0].decode('cp1251')
root = os.path.abspath(a.out).replace('/', '\\') + '\\'
values = {
    'Graphics.Resolution': a.size, 'Graphics.Mode': '0', 'Graphics.SystemCursors': '1',
    'Packs': ', '.join('"%s"' % x for x in a.packs.split(',')),
    'AppPath': '"%s"' % root, 'Show Intro': '0', 'First Time': '0', 'Main Game Full Screen': '0',
    'Main Game Show Menu': '0', 'Update.CheckAtStart': '0', 'Sys.CPU.ReduceUsage': '0', 'UI.ClipCursor': '0',
    'Music Volume': '0', 'Sound Volume': '0', 'Last Music Volume': '0', 'Last Sound Volume': '0', 'Autosave': '1',
    'Network Default Name': '"Player"',  # ours without settings; it goes into rumours
}
for key, value in values.items():
    pattern = re.compile(r'^<%s>.*$' % re.escape(key), re.M)
    line = '<%s> = %s' % (key, value)
    text = pattern.sub(lambda m: line + ('\r' if m.group(0).endswith('\r') else ''), text) if pattern.search(text) \
        else text.rstrip() + '\r\n' + line + '\r\n'
open(ini, 'wb').write(text.encode('cp1251'))
shutil.copy2(ini, ini + '.start')  # a run saves its settings: turn_pass.py and repeat_game.py start each from this one
ini = os.path.join(a.out, '_HD3_Data', 'Packs', 'SoD_SP', 'SoD_SP.ini')
raw = open(ini, 'rb').read()
raw = re.sub(rb'(?m)^(\s*CheckUpdate\s*=\s*)\d+', rb'\g<1>0', raw)
open(ini, 'wb').write(raw)
print('made', a.out)
