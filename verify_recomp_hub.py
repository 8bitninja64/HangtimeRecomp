"""Recomp Hub support (recomp-hub.toml, schema 1; FULL_GAME.md "Recomp Hub"), checked without a build:
  - the manifest parses; its known dump (size, CRC32, SHA-256) is the verified ROM; its update
    repository is the public repository (public/export.json); prepare runs `--prepare {input:game}`
    and waits for hangtime_game.ready;
  - every hangtime.ini key an option, graphics preset or safe mode writes is a key the runtime reads,
    every cheat offered is an available cheat in cheats.cpp and every available cheat is offered;
    safe mode switches every cheat off;
  - it offers the same keys and values as recomplauncher.json (the other launcher's manifest), so
    both stay in step with the game's own launcher;
  - the update preserve list holds every file the game's own updater keeps (update_check.cpp
    keep_installed) and the built module; the update assets are the fixed names package_release.py
    writes for non-PERSONAL packages;
  - `hangtime --version` (when built) gives a version Recomp Hub reads (first token starting with a
    digit) equal to package_release.py's VER;
  - with --hub DIR (a checkout of Recomp Hub; needs cargo), its own manifest parser and validator
    (crate hub-manifest) accept the file. Recomp Hub itself is not changed: a scratch crate in a
    temporary folder depends on it by path.
"""
import json, re, shutil, subprocess, sys, tempfile, tomllib, zlib, hashlib
from pathlib import Path

P = Path(__file__).resolve().parent
sys.path.insert(0, str(P))
import hangtime_paths

HUB = tomllib.loads((P / 'recomp-hub.toml').read_text(encoding='utf-8'))
LAUNCHER = json.loads((P / 'recomplauncher.json').read_text(encoding='utf-8'))


def row_sets(row):
    if row.get('kind') == 'slider':
        return {row['key']: None}
    out = {}
    for c in row['choices']:
        for k, v in c['set'].items():
            out.setdefault(k, set()).add(v)
    return out


def check():
    assert HUB['schema'] == 1
    rom = hangtime_paths.rom_bytes()
    game = next(i for i in HUB['inputs'] if i['id'] == 'game')
    known = game['known'][0]
    assert known['size'] == len(rom), 'known size'
    assert known['crc32'] == f'{zlib.crc32(rom) & 0xFFFFFFFF:08x}', 'known crc32'
    assert known['sha256'] == hashlib.sha256(rom).hexdigest(), 'known sha256'
    assert set(game['extensions']) == {'z64', 'n64', 'v64'}
    export = json.loads((P / 'public/export.json').read_text(encoding='utf-8'))
    assert HUB['updates']['repository'] == export['GITHUB_SLUG'], (HUB['updates']['repository'], export['GITHUB_SLUG'])
    assert HUB['launch']['args'] == ['{input:game}']
    assert HUB['launch']['windows']['program'] == ['hangtime.exe'] and HUB['launch']['linux']['program'] == ['hangtime']
    step = HUB['prepare']['steps'][0]
    assert step['args'] == ['--prepare', '{input:game}'] and step['done'] == ['{game_dir}/hangtime_game.ready']
    assert HUB['paths']['config'] == '{game_dir}/hangtime.ini' and HUB['paths']['config_style'] == 'flat'

    # Keys and values written to hangtime.ini.
    src = ''.join((P / 'full_runtime' / f).read_text(encoding='utf-8') for f in ('launcher.cpp', 'launcher_ui.cpp', 'main.cpp', 'input_map.cpp'))
    cheats_src = (P / 'full_runtime/cheats.cpp').read_text(encoding='utf-8')
    available = set(re.findall(r'\{"([a-z_0-9]+)", "[^"]+", "[^"]+", O::\w+, G::\w+, S::\w+, "[^"]*", true', cheats_src))
    values = {}
    for cat in HUB['options']['categories']:
        for row in cat['rows']:
            for k, v in row_sets(row).items():
                values.setdefault(k, set()).update(v or ())
    written = set(values)
    for p in HUB['graphics']['presets']:
        written |= set(p['set'])
    written |= set(HUB['safe_mode']['config'])
    offered = {k[6:] for k in values if k.startswith('cheat.')}
    for k in written:
        if not k.startswith('cheat.'):
            assert f'"{k}"' in src or f'{k}=' in src, f'key {k} is not read by the runtime'
        else:
            assert k[6:] in available, f'{k} is not an available cheat'
    assert offered == available, f'cheats: manifest-only {sorted(offered - available)}, missing {sorted(available - offered)}'
    assert {k[6:] for k, v in HUB['safe_mode']['config'].items() if k.startswith('cheat.') and v == '0'} == available, 'safe mode must switch every cheat off'
    for p in HUB['graphics']['presets']:
        for k, v in p['set'].items():
            assert k not in values or v in values[k], f'preset {p["id"]}: {k}={v} is not a value the options offer'

    # The same keys and values as recomplauncher.json.
    rl = {}
    for s in LAUNCHER['settings']:
        if 'slider' in s:
            rl.setdefault(s['slider']['key'], set())
        for k, v in s.get('defaults', {}).items():
            rl.setdefault(k, set()).add(str(v))
        for o in s.get('choices', []):
            for k, v in o['set'].items():
                rl.setdefault(k, set()).add(str(v))
    missing = sorted(k for k in rl if k not in values)
    assert not missing, f'recomplauncher.json keys missing here: {missing}'
    for k, vs in rl.items():
        extra = {v for v in vs if values[k] and v not in values[k] and not (k.startswith('cheat.') and v in ('0', '1'))}
        assert not extra, f'{k}: recomplauncher.json values {sorted(extra)} not offered here ({sorted(values[k])})'

    # Updates.
    keep = re.search(r'bool keep_installed\(.*?\{(.*?)\n\}', (P / 'full_runtime/update_check.cpp').read_text(encoding='utf-8'), re.S).group(1)
    kept = set(re.findall(r'first == "([^"]+)"', keep))
    preserve = set(HUB['updates']['preserve'])
    assert kept <= preserve, f'preserve lacks {sorted(kept - preserve)}'
    assert {'hangtime_game.dll', 'hangtime_game.so', 'hangtime_game.ready', 'hangtime_data'} <= preserve
    assert HUB['updates']['assets'] == {'windows': ['HangtimeRecomp-win64.zip'], 'linux': ['HangtimeRecomp-linux-x86_64.tar.gz']}
    pkg = (P / 'package_release.py').read_text(encoding='utf-8')
    assert "name.rsplit('-', 1)[0]" in pkg and "'recomp-hub.toml'" in pkg and 'kit.id' in pkg, 'package_release.py: fixed-name copy, manifest copy or kit id missing'
    # The bundled launcher: the pinned Recomp Hub release, its license and notices, and the third-party entry.
    for needle in ("fetch_recomp_hub.fetch(", "('launcher' + EXE)", "'LICENSE-launcher.txt'", "'THIRD_PARTY_NOTICES.txt'"):
        assert needle in pkg, f'package_release.py: bundled launcher: {needle} missing'
    sys.path.insert(0, str(P / 'tools'))
    import fetch_recomp_hub, third_party
    hub = next(c for c in third_party.COMPONENTS if c[0].startswith('Recomp Hub'))
    assert hub[1] == fetch_recomp_hub.VERSION and hub[2] == 'GPL-3.0-or-later', (hub[1], fetch_recomp_hub.VERSION)
    assert all(len(d) == 64 for _, d, _ in fetch_recomp_hub.ASSETS.values())
    link = (P / 'full_runtime/launcher_link.cpp').read_text(encoding='utf-8')
    assert '"launcher.exe"' in link and '"launcher"' in link, 'launcher_link.cpp no longer finds launcher(.exe)'
    ver = re.search(r"^VER = '([^']+)'", pkg, re.M).group(1)
    exe = P / 'full_runtime/build/Release/hangtime.exe'
    if exe.exists():
        out = subprocess.run([str(exe), '--version'], capture_output=True, text=True, timeout=30).stdout
        line = next(l for l in out.splitlines() if l.strip())
        token = next(t for t in line.split() if t[:1].isdigit() or (t[:1] in 'vV' and t[1:2].isdigit()))
        assert token.lstrip('vV') == ver, f'--version {token!r} vs package_release.py VER {ver}'
        print(f'static: --version "{line.strip()}" -> {token}')
    print(f'static: known dump, repository, prepare, {len(written) - len([k for k in written if k.startswith("cheat.")])} keys, '
          f'{len(offered)} cheats, safe mode, recomplauncher.json parity ({len(rl)} keys), preserve, assets OK')


def check_with_hub(hub_dir):
    cargo = shutil.which('cargo')
    assert cargo, '--hub needs cargo'
    crate = Path(hub_dir) / 'crates/hub-manifest'
    assert (crate / 'Cargo.toml').exists(), f'{crate} is not Recomp Hub\'s manifest crate'
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        (t / 'src').mkdir()
        (t / 'Cargo.toml').write_text('[package]\nname = "hubcheck"\nversion = "0.0.0"\nedition = "2021"\n\n[dependencies]\n'
                                      f'hub-manifest = {{ path = {json.dumps(crate.as_posix())} }}\n', encoding='utf-8')
        (t / 'src/main.rs').write_text('fn main() {\n    let p = std::env::args().nth(1).unwrap();\n'
                                       '    let m = hub_manifest::Manifest::load(std::path::Path::new(&p)).unwrap_or_else(|e| { eprintln!("load: {e}"); std::process::exit(1) });\n'
                                       '    let problems = m.validate();\n'
                                       '    for p in &problems { eprintln!("problem: {p}"); }\n'
                                       '    if !problems.is_empty() { std::process::exit(1) }\n'
                                       '    println!("ok: {} ({})", m.game.name, m.game.id);\n}\n', encoding='utf-8')
        r = subprocess.run([cargo, 'run', '--quiet', '--release', '--', str(P / 'recomp-hub.toml')], cwd=t, capture_output=True, text=True, timeout=1800)
        assert r.returncode == 0, f'Recomp Hub refused the manifest:\n{r.stderr[-3000:]}'
        print(f'hub: Recomp Hub\'s parser and validator ({hub_dir}): {r.stdout.strip()}')


if __name__ == '__main__':
    check()
    if '--hub' in sys.argv:
        check_with_hub(sys.argv[sys.argv.index('--hub') + 1])
    print('PASS')
