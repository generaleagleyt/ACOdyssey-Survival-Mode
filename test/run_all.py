"""Runs every stand-in scenario (test/host.cpp) and keeps what each one produced, to check a change at once or to
compare two builds (before / after) line by line.

Usage: python test/run_all.py <out folder> [scenario ...]      (default: all; about 3 minutes)
       python test/run_all.py --compare <folder A> <folder B>   (log lines that differ, times and addresses ignored)

Each scenario gets <out>/<name>/ with the plugins, its ini, host.out (what the stand-in printed), the plugins' logs and
the screenshots. Plugins come from this project's build (Survival.asi, TestHost.exe) and, for "menu", the ACO Mod Menu's
build next to this project, for "cameramod", Third Person Camera Editor's build, and for "research", ACO Research's build (with an ini that turns every tool on and a
probe list for the stand-in's key routine).
"""
import os
import re
import shutil
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, 'build', 'Release')
HOST = os.path.join(BUILD, 'TestHost.exe')
MENU_ROOT = os.path.join(os.path.dirname(ROOT), 'ACO Mod Menu')
RESEARCH_ROOT = os.path.join(os.path.dirname(ROOT), 'ACO Research')
CAMERA_ROOT = os.path.join(os.path.dirname(ROOT), 'ACO Camera')

# ---- Knobs: scenario -> (seconds, ini lines, extra files) -----------------------------------------------------------
BASE_INI = ['[General]', 'PauseWhenUnfocused=0']
SCENARIOS = {
    'start': (8, [], []),
    'saves': (48, ['[Debug]', 'SettleAfterLoadingSeconds=0'], []),  # quick eating right after a load: no settle wait
    'health': (46, ['[Drain]', 'FoodHours=0.01', '[Debug]', 'DebugKeys=1'], []),
    'pad': (12, [], []),
    'torch': (18, ['[Saves]', 'PerSave=0'], []),
    'menu': (23, [], ['menu']),
    'research': (23, [], ['research']),
    'camera': (11, [], ['research', 'camera']),
    'cameramod': (20, [], ['cameramod', 'research']),
}
# Per-situation lines in Third Person Camera Editor's test ini (no [Walking]: the plugin must add its default, Close "like running").
CAMERA_SITUATIONS = ['[Sneaking]', 'Close=0, 0, 0.2', '[Swimming]', 'Close=0.25, -0.35, 0', '[Aiming]', 'Close=0, -0.7, 0']
CAMERA_LIST = os.path.join(RESEARCH_ROOT, 'data', 'ACOResearch-Camera.txt')  # tools/make_camera_table.py
RESEARCH_INI = ['[Research]', 'MarkKey=F11', 'SnapshotKey=F10', '[ObjectLog]', 'Enabled=1',
                '[ValueTrace]', 'Item1=00000167ACE055A9']   # the stand-in bag's Torch
RESEARCH_PROBE = 'SurvivalTest_KeyDown'                     # a stand-in routine both plugins call every frame


def write_ini(path, lines, base=BASE_INI):
    text = '\r\n'.join(base + lines) + '\r\n'
    with open(path, 'wb') as f:
        f.write(b'\xff\xfe' + text.encode('utf-16-le'))   # UTF-16 with BOM, as the plugin expects


def export_rva(exe, name):
    """The RVA of an exported function of a 64-bit .exe (for the stand-in's probe list)."""
    b = open(exe, 'rb').read()
    pe = struct.unpack_from('<I', b, 0x3C)[0]
    nsec, optsize = struct.unpack_from('<H', b, pe + 6)[0], struct.unpack_from('<H', b, pe + 20)[0]
    sections = [struct.unpack_from('<IIII', b, pe + 24 + optsize + i * 40 + 8) for i in range(nsec)]

    def off(rva):
        for vsize, va, rsize, raw in sections:
            if va <= rva < va + max(vsize, rsize):
                return rva - va + raw
        raise ValueError(hex(rva))
    exp = off(struct.unpack_from('<I', b, pe + 24 + 112)[0])
    count, funcs, names, ords = struct.unpack_from('<IIII', b, exp + 24)
    for i in range(count):
        n = off(struct.unpack_from('<I', b, off(names) + 4 * i)[0])
        if b[n:b.index(b'\0', n)].decode() == name:
            o = struct.unpack_from('<H', b, off(ords) + 2 * i)[0]
            return struct.unpack_from('<I', b, off(funcs) + 4 * o)[0]
    raise KeyError(name)


def run(out, name):
    seconds, ini, extras = SCENARIOS[name]
    d = os.path.join(out, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    shutil.copy(os.path.join(BUILD, 'Survival.asi'), d)
    write_ini(os.path.join(d, 'Survival.ini'), ini)
    if 'menu' in extras:
        shutil.copy(os.path.join(MENU_ROOT, 'build', 'Release', 'ModMenu.asi'), d)
        os.makedirs(os.path.join(d, 'ModMenu'))
        shutil.copy(os.path.join(MENU_ROOT, 'data', 'ModMenu', 'Mod Menu.ini'), os.path.join(d, 'ModMenu'))
        shutil.copy(os.path.join(ROOT, 'data', 'ModMenu', 'Survival Mode.ini'), os.path.join(d, 'ModMenu'))
    if 'research' in extras:
        shutil.copy(os.path.join(RESEARCH_ROOT, 'build', 'Release', 'ACOResearch.asi'), d)
        camera = ['[Camera]', 'TestKey=F7' if 'camera' in extras else 'TestKey=', 'InUseKey=F8' if 'cameramod' in extras else 'InUseKey=']
        write_ini(os.path.join(d, 'ACOResearch.ini'), RESEARCH_INI + camera, base=[])
        with open(os.path.join(d, 'ACOResearch-Probes.txt'), 'w') as f:
            f.write(f'{export_rva(HOST, RESEARCH_PROBE):X} {RESEARCH_PROBE}\n')
    if 'camera' in extras:
        shutil.copy(CAMERA_LIST, d)
    if 'cameramod' in extras:   # Third Person Camera Editor with the Mod Menu and its page; the preset in use starts at 1
        shutil.copy(os.path.join(CAMERA_ROOT, 'build', 'Release', 'ThirdPersonCameraEditor.asi'), d)
        write_ini(os.path.join(d, 'ThirdPersonCameraEditor.ini'), ['[General]', 'Preset=1', 'NextPresetKey=F9'] + CAMERA_SITUATIONS, base=[])
        shutil.copy(os.path.join(MENU_ROOT, 'build', 'Release', 'ModMenu.asi'), d)
        os.makedirs(os.path.join(d, 'ModMenu'))
        shutil.copy(os.path.join(MENU_ROOT, 'data', 'ModMenu', 'Mod Menu.ini'), os.path.join(d, 'ModMenu'))
        shutil.copy(os.path.join(CAMERA_ROOT, 'data', 'ModMenu', 'Third Person Camera Editor.ini'), os.path.join(d, 'ModMenu'))
    args = [HOST, d, str(seconds), os.path.join(d, 'shot.bmp')] + ([name] if name != 'start' else [])
    with open(os.path.join(d, 'host.out'), 'w', encoding='utf-8', errors='replace') as f:
        r = subprocess.run(args, stdout=f, stderr=subprocess.STDOUT, timeout=seconds + 60)
    crash = 'CRASH' in open(os.path.join(d, 'host.out'), encoding='utf-8', errors='replace').read()
    print(f'{name:8s} exit {r.returncode}{"  CRASH" if crash else ""}')
    if name == 'cameramod':  # F8 reads while Close is on: ACO Research must still name B (Third Person Camera Editor gives the game's numbers)
        log = os.path.join(d, 'ACOResearch.log')
        text = open(log, encoding='utf-8', errors='replace').read() if os.path.exists(log) else ''
        named = re.search(r'camera in use #1: +object \d+ ACD_Ground#12 ', text) is not None
        print(f'{"":8s} research names the running camera under a look: {"OK" if named else "FAIL"}')


NOISE = [(re.compile(r'^\[\d\d:\d\d:\d\d\.\d{3}\] '), ''), (re.compile(r'0x[0-9A-Fa-f]{6,}|[0-9A-F]{12,16}'), '#'),
         (re.compile(r'\d+(\.\d+)? (ms|s)\b'), 'N s'), (re.compile(r't=\d+\.\d'), 't=N')]


def norm(path):
    if not os.path.exists(path):
        return []
    out = []
    for line in open(path, encoding='utf-8', errors='replace'):
        for rx, rep in NOISE:
            line = rx.sub(rep, line)
        out.append(line.rstrip())
    return out


def compare(a, b):
    import difflib
    for name in SCENARIOS:
        for f in ('host.out', 'Survival.log', 'ModMenu.log', 'ACOResearch.log', 'ThirdPersonCameraEditor.log'):
            la, lb = norm(os.path.join(a, name, f)), norm(os.path.join(b, name, f))
            if la == lb:
                continue
            diff = [l for l in difflib.unified_diff(la, lb, lineterm='', n=0) if not l.startswith(('---', '+++', '@@'))]
            print(f'== {name}/{f}: {len(diff)} lines differ')
            for l in diff[:40]:
                print('   ' + l)


def main():
    if sys.argv[1] == '--compare':
        compare(sys.argv[2], sys.argv[3])
        return
    out = sys.argv[1]
    names = sys.argv[2:] or list(SCENARIOS)
    for n in names:
        run(out, n)


if __name__ == '__main__':
    main()
