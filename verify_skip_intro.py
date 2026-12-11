"""Skip intro (skip_intro=1 / --skip-intro, full_runtime/main.cpp skip_intro_buttons and
hangtime_skip_intro_screen; FULL_GAME.md "Skip intro").

Three runs of the Windows build, no scripted input, 22 s each (~1.5 min):
  one controller  --skip-intro: the first-boot one-controller notice (0x800479C4), legal screen
                  (0x800477A0) and Williams/Midway logos (0x80047748) are skipped, the game's mode
                  word reaches the title menu (12) within 5 s, the presses end there
                  (SKIP_INTRO done ... mode=12) and the game stays on the title menu (no player
                  select / later modes) until the end of the run or its own idle timeout (~18 s, back to attract);
  four controllers --skip-intro --controllers 4: the same without a notice to skip;
  off (control):  no SKIP_INTRO line and no title menu: the original intro and attract run untouched.
The presses go through the normal controller callback (Start, player 1). Screenshots in
captures/skip/verify_*.png (game content, local only): title art / title menu with START GAME /
OPTIONS when on; the intro screens when off.
"""
import re, subprocess, sys
from pathlib import Path

P = Path(__file__).resolve().parent
for _d in ('test_logs', 'captures/skip'): (P / _d).mkdir(parents=True, exist_ok=True)
assert (P / 'full_runtime/build/Release/hangtime.exe').exists(), 'run build_full.py first'

def run(name, args):
    log = P / f'test_logs/skip_intro_{name}'
    r = subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(P / 'full_runtime/capture_window.ps1'),
                        '-Shots', '3,6,22', '-OutPrefix', str(P / f'captures/skip/verify_{name}'),
                        '-GameArgs', '--background --no-keyboard ' + args, '-Log', str(log)],
                       cwd=P, capture_output=True, text=True, timeout=120)
    assert r.returncode == 0, r.stdout + r.stderr
    err = Path(str(log) + '.err.txt').read_text(errors='replace')
    assert not re.search(r'^(FAIL|CRASH)', err, re.M), err[-2000:]
    modes = [(float(t), int(m)) for t, m in re.findall(r'^MODE poll=\d+ vi=\d+ t=([\d.]+) mode=(-?\d+)', err, re.M)]
    # Before the attract (mode 1) the word can briefly hold boot-time memory (seen once: 4167 at
    # VI 52, 0 again at VI 53, before the game's first controller poll); compare from mode 1 on.
    first = next((i for i, (_, m) in enumerate(modes) if m == 1), len(modes))
    assert all(m != 12 for _, m in modes[:first]), modes
    return err, [(0.0, 0)] + modes[first:]

for name, args, notice in (('one', '--skip-intro', True), ('four', '--skip-intro --controllers 4', False)):
    err, modes = run(name, args)
    skipped = re.findall(r'^SKIP_INTRO screen 0x([0-9A-F]{8}) skipped', err, re.M)
    expected = (['800479C4'] if notice else []) + ['800477A0', '80047748']
    assert skipped == expected, f'{name}: skipped screens {skipped}, expected {expected}'
    title = [t for t, m in modes if m == 12]
    assert title and title[0] <= 5, f'{name}: title menu not reached within 5 s: {modes}'
    assert re.search(r'^SKIP_INTRO done poll=\d+ mode=12$', err, re.M), f'{name}: presses did not end at the title menu'
    # The title menu left idle returns to the attract (mode 1) after ~18 s (the game's own timeout,
    # measured 17.9 s); anything else after the title menu, or a return sooner, is a failure.
    later = modes[3:]
    assert [m for _, m in modes[:3]] == [0, 1, 12] and all(m == 1 and t - title[0] >= 15 for t, m in later[:1]) and len(later) <= 1, \
        f'{name}: expected modes 0, 1, 12 (title menu kept until its idle timeout): {modes}'
    print(f'{name}: screens skipped {skipped}, title menu at {title[0]:.1f} s, presses ended there, stayed on the title menu')

err, modes = run('off', '')
assert 'SKIP_INTRO' not in err and 12 not in [m for _, m in modes], f'off: {modes}'
print(f'off: no presses, attract untouched (modes {[m for _, m in modes]})')
print('PASS: skip intro (notice/legal/logos skipped, one and four controllers reach and keep the title menu; off unchanged)')
