"""Recomp Options regression (full_runtime/recomp_options.cpp, FULL_GAME.md "Recomp Options").

RECOMP and CHEATS in the game's own GAME OPTIONS menu, driven through the real input paths and
checked in the log (the runtime's OPTIONS/VIDEO lines), in hangtime.ini and, for the original menu,
in the game's mode word. Sequential runs, one data folder (--data-dir, under captures/, so the
player's own settings are never read or written):
  gamepad  - SDL virtual gamepad, fresh folder: every category page and a cheat page; Widescreen
             off (applied live), MSAA 2x + sprites ALL, volume 90, launcher skipped, Infinite Turbo
             on; BACK returns to GAME OPTIONS on the item opened; EXIT then goes to the attract
             mode as in the original game; all of it saved;
  keyboard - real keyboard messages (Windows), same folder: the saved Widescreen off is shown
             again (reload), resolution 720p applied live, GRAPHICS reset to defaults, pad 2 as
             player 3, graphics API Vulkan (saved for the next start, this run stays D3D12);
  restart  - scripted controller, same folder: the run starts on Vulkan; the API is set back;
  off      - recomp_options=0 in hangtime.ini (own folder): the original four-item menu, EXIT to the
             attract mode.
Screenshots land in captures/recomp_options/ for inspection (not part of the oracle).
Usage: verify_recomp_options.py [gamepad|keyboard|restart|off ...]
"""
import re, shutil, subprocess, sys
from pathlib import Path

P = Path(__file__).resolve().parent
OUT = P / 'captures/recomp_options'
DATA = OUT / 'data'

def nav(flag, start, down, pick, steps, left='DL', right='DR', up='DU'):
    """Title menu -> OPTIONS (mode 13), then `steps` = [(polls into mode 13, D|U|A|L|R)]."""
    s = [f'{flag} m1+200..2000/45:{start}', f'{flag} m12+40:{down}', f'{flag} m12+80:{start}']
    names = {'D': down, 'U': up, 'A': pick, 'L': left, 'R': right}
    return ' '.join(s + [f'{flag} m13+{t}:{names.get(c, c)}' for t, c in steps])

def seq(*parts):
    """Press lists: ('D'|'U', n) moves n times, ('A',) picks, ('L'|'R',) changes a value; 20-60 polls apart."""
    t, out = 60, []
    for p in parts:
        n = p[1] if len(p) > 1 else 1
        for _ in range(n):
            out.append((t, p[0])); t += 20 if p[0] in 'DU' else 60
        t += 40
    return out

# Main column: SWITCHES SETTINGS CONTROLLER RECOMP CHEATS EXIT; RECOMP: DISPLAY GRAPHICS AUDIO
# CONTROLS SYSTEM BACK; slider pages: rows then RESET; CHEATS: CHEATS 1..n BACK. The game's
# column wraps (Down on the last pill selects the first; Up on the first, the last).
def gamepad_steps(windows):   # SYSTEM has the graphics API row on Windows only (Linux: Vulkan)
    return seq(('D', 3), ('A',),                                   # RECOMP
               ('A',), ('D', 1), ('L',), ('A',),                   # DISPLAY: Widescreen off
               ('D', 1), ('A',), ('R',), ('D', 1), ('R',), ('A',), # GRAPHICS: MSAA 2x, sprites ALL
               ('D', 1), ('A',), ('L',), ('A',),                   # AUDIO: volume 90
               ('D', 2), ('A',), ('D', 1 if windows else 0), ('R',), ('A',),   # SYSTEM: launcher skipped
               ('D', 1), ('A',),                                   # BACK -> GAME OPTIONS on RECOMP
               ('D', 1), ('A',), ('A',), ('R',), ('A',),           # CHEATS -> CHEATS 1: Infinite Turbo
               ('U', 1), ('A',),                                   # BACK (wraps) -> GAME OPTIONS on CHEATS
               ('D', 1), ('A',))                                   # EXIT
KEYBOARD = seq(('D', 3), ('A',),
               ('A',), ('D', 2), ('R',), ('A',),                  # DISPLAY: 720p (Widescreen shown off)
               ('D', 1), ('A',), ('D', 3), ('R',), ('A',),        # GRAPHICS: RESET -> defaults
               ('D', 2), ('A',), ('D', 2), ('R',), ('A',),        # CONTROLS: pad 2 as player 3
               ('D', 1), ('A',), ('R',), ('A',),                  # SYSTEM: API Vulkan
               ('D', 1), ('A',), ('D', 2), ('A',))                # BACK, EXIT
RESTART = seq(('D', 3), ('A',), ('D', 4), ('A',), ('L',), ('A',), ('D', 1), ('A',), ('D', 2), ('A',))
OFF = seq(('D', 3), ('A',))

def run(name, args, shots, expect, ini=None, absent=(), fresh=False, data=DATA):
    if fresh and data.exists(): shutil.rmtree(data)
    log = P / f'test_logs/recomp_options_{name}'
    r = subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(P / 'full_runtime/capture_window.ps1'),
                        '-Shots', ','.join(map(str, shots)), '-OutPrefix', str(OUT / name),
                        '-GameArgs', f'--background --no-launcher --data-dir {data} ' + args, '-Log', str(log)],
                       cwd=P, capture_output=True, text=True, timeout=max(shots) + 120)
    text = Path(str(log) + '.err.txt').read_text(errors='replace')
    assert r.returncode == 0, f'{name}: executable exited early:\n' + r.stdout[-500:] + text[-3000:]
    assert not re.search(r'^(FAIL|CRASH)', text, re.M), text[-3000:]
    pos = 0
    for e in expect:   # in this order
        m = re.compile(e, re.M).search(text, pos)
        assert m, f'{name}: expected (in order) {e!r}; OPTIONS/VIDEO lines:\n' + '\n'.join(
            l for l in text.splitlines() if l.startswith(('OPTIONS', 'VIDEO', 'MODE', 'WIDESCREEN', 'RT64 setup')))
        pos = m.end()
    for a in absent: assert not re.search(a, text, re.M), f'{name}: unexpected {a!r}'
    if ini:
        saved = dict(l.split('=', 1) for l in (data / 'hangtime.ini').read_text().splitlines() if '=' in l and not l.startswith('#'))
        for k, v in ini.items(): assert saved.get(k) == v, f'{name}: hangtime.ini {k}={saved.get(k)!r}, expected {v!r}'
    print(f'{name} PASS')

APPLIED = r'^OPTIONS settings applied$'   # WIDESCREEN/VIDEO lines come from other threads, before or after it
MODE1 = r'^MODE poll=\d+ vi=\d+ t=[\d.]+ mode=1$'
def gamepad_args(windows=True): return '--no-keyboard --virtual-pad ' + nav('--pad-press', 'START', 'DD', 'A', gamepad_steps(windows))
GAMEPAD_EXPECT = [   # also verify_linux.py --options
        r'^OPTIONS recomp options in GAME OPTIONS: on$', r'^OPTIONS game options with RECOMP$', r'^OPTIONS column recomp options \(poll',
        r'^OPTIONS page DISPLAY closed MODE=WINDOWED WIDE=OFF RES=AUTO \(poll', r'^WIDESCREEN off$',
        r'^OPTIONS page GRAPHICS closed MSAA=2X 2D=ALL FILT=3-POINT \(poll', r'^VIDEO changed msaa=2 .*upscale2d=2',
        r'^OPTIONS page AUDIO closed VOL=90 \(poll', APPLIED, r'^OPTIONS page SYSTEM closed .*START=SKIPPED INTRO=SHOWN \(poll', APPLIED,
        r'^OPTIONS column game options \(poll', r'^OPTIONS column cheats \(poll', r'^OPTIONS page CHEATS closed Infinite Turbo=ON ', APPLIED,
        r'^OPTIONS column game options \(poll', MODE1]
GAMEPAD_INI = {'widescreen': '0', 'msaa': '2', 'upscale2d': '2', 'master_volume': '90', 'skip_launcher': '1', 'cheat.unlimited_turbo': '1'}
def gamepad():
    run('gamepad', gamepad_args(), (14, 24, 34, 44, 54, 64), GAMEPAD_EXPECT, ini=GAMEPAD_INI, fresh=True)
def keyboard():
    run('keyboard', nav('--key-press', 'RETURN', 'DOWN', 'S', KEYBOARD, 'LEFT', 'RIGHT', 'UP'),
        (14, 24, 34, 44, 54), [
        r'^RT64 setup ok api=D3D12$', r'^OPTIONS game options with RECOMP$',
        r'^OPTIONS page DISPLAY closed MODE=WINDOWED WIDE=OFF RES=720P \(poll', r'^VIDEO changed .*resolution=3\.00',
        r'^OPTIONS page GRAPHICS closed MSAA=OFF 2D=SCALED FILT=3-POINT \(defaults\) \(poll', r'^VIDEO changed msaa=0 .*upscale2d=1 three_point=1',
        r'^OPTIONS page CONTROLS closed KEYB=PLAYER 1 PADS=AUTO PAD2=PLAYER 3 \(poll', APPLIED,
        r'^OPTIONS page SYSTEM closed API=VULKAN ', APPLIED, MODE1],
        ini={'resolution': '720', 'msaa': '0', 'upscale2d': '1', 'pad_order': '1324', 'graphics_api': 'vulkan', 'widescreen': '0'},
        absent=[r'^RT64 setup ok api=Vulkan$'])
def restart():
    run('restart', '--no-keyboard ' + nav('--press-frame', 'START', 'DD', 'A', RESTART), (16, 24, 32), [
        r'^RT64 setup ok api=Vulkan$', r'^OPTIONS page SYSTEM closed API=D3D12 ', APPLIED, r'^OPTIONS column game options \(poll', MODE1],
        ini={'graphics_api': 'd3d12'})
def off():
    data = OUT / 'data_off'
    if data.exists(): shutil.rmtree(data)
    data.mkdir()
    (data / 'hangtime.ini').write_text('recomp_options=0\n')
    run('off', '--no-keyboard ' + nav('--press-frame', 'START', 'DD', 'A', OFF), (13, 20), [
        r'^OPTIONS recomp options in GAME OPTIONS: off$', r'^MODE poll=\d+ vi=\d+ t=[\d.]+ mode=13$', MODE1],
        absent=[r'^OPTIONS game options with RECOMP$'], ini={'recomp_options': '0'}, data=data)

RUNS = {'gamepad': gamepad, 'keyboard': keyboard, 'restart': restart, 'off': off}
if __name__ == '__main__':   # Windows (capture_window.ps1); Linux: verify_linux.py --options
    for _d in ('test_logs', 'captures/recomp_options'): (P / _d).mkdir(parents=True, exist_ok=True)   # git-ignored
    assert (P / 'full_runtime/build/Release/hangtime.exe').exists(), 'run build_full.py first'
    names = sys.argv[1:] or list(RUNS)
    for n in names: RUNS[n]()
    print('PASS: Recomp Options (' + ', '.join(names) + ')')
