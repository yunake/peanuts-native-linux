#!/usr/bin/env python3
"""Peanuts Native for Linux: the launcher's helper, run with the bundled Python inside the build engine (a copy of the peanuts-native tools).

  pnl_tool.py launch <pack folder> <game .nup or nsp-direct.tsv> <data folder>
      Everything the host needs to start a built game, as KEY=value lines on stdout (what the Android launcher's GameActivity.start and
      GenericProfile.envLines work out): DM_ROMFS, the add-on links (DM_AOC_DIR), the generic host's runtime profile (DM_PROFILE_*), the pack's
      title / version / application. Errors: a line "error: <text>" and exit code 1.
  pnl_tool.py probe-nup <file.nup>
      The title of a .nup the launcher found in the games folder: lines "title <id>", "app <id>", "version <n>", "name <text>", "addons <n>".
  pnl_tool.py catalog <games.json> <out.tsv>
      The supported games (peanuts/games.json) as tab-separated rows for the launcher: title ID, name, builds (display=number,...), companion.
  pnl_tool.py import-mod <title id> <mod folder or .zip> <mods folder> [name] [--game <game .nup>]
      A mod the game's profile has a port for (dm/games/<id>/mod_ports, e.g. CTGP Deluxe) is installed as the port lays it out (Java: modport.jar).
      A mod (Atmosphère / Eden / yuzu layout: romfs, exefs, exefs_patches, cheats, at any depth) copied into <mods folder>/<name>/ with those folders
      at its top. Prints "name=<name>" and "kinds=<romfs,exefs,...>".
  pnl_tool.py extract <file.nup> <path inside> <out file>
      One file out of a .nup, e.g. base/exefs/main or base/romfs/Data/Managed/Metadata/global-metadata.dat (update/<version>/... for an update).
  pnl_tool.py pchtxt <file.pchtxt> <out folder>
      An IPSwitch text patch (yuzu / Eden: exefs/*.pchtxt) as the IPS32 file Atmosphère and the builder read: <out folder>/<its @nsobid>.ips, from its
      @enabled blocks (offsets plus @flag offset_shift; values as the bytes written, or "text"). Prints "ips=<path> records=<n>".
  pnl_tool.py import-dsmod <file.dsmod.zip> <companions folder>
      An Eden Duo companion package, checked and unpacked into <companions folder>/<title id>/. Prints "title_id=<id>" and "name=<text>".
      A package whose module is built only for Android (android-arm64-v8a) gets a linux-aarch64 copy that runs on libpnl_bionic.so ("converted=...").
  pnl_tool.py steam-accent
      The accent colour of Steam's own interface as "#rrggbb": its --gpColor-Blue, which Decky CSS Loader themes change, read from Steam's
      debugging port (localhost:8080, on while Decky runs) and resolved by Steam itself. Steam's default, #1a9fff, when that port is not there.
"""
import json, os, shutil, struct, sys
from pathlib import Path

ENGINE = Path(__file__).resolve().parent
sys.path.insert(0, str(ENGINE / 'dm' / 'tools'))
sys.path.insert(0, str(ENGINE / 'dm' / 'peanuts' / 'profile'))


def fail(msg):
    print(f'error: {msg}')
    sys.exit(1)


def read_pack(d):
    rows = {}
    p = d / 'pack.tsv'
    if not p.is_file(): fail(f'{d} has no pack.tsv: build the game again')
    for line in p.read_text(encoding='utf-8').splitlines():
        if not line or line.startswith('#'): continue
        k, _, v = line.partition('\t')
        rows.setdefault(k, []).append(v)
    one = lambda k: (rows.get(k) or [''])[0]
    if one('format') != '1': fail(f'pack format {one("format")!r}, this launcher reads 1: build the game again')
    if one('target') != 'android': fail(f'not a pack for the Android host (target {one("target")!r}): build the game again')
    return rows, one


def selector_of(romfs_rel, version):
    """pack.tsv's romfs row names <name>.nup:<selector>/romfs; a pack made from a folder names the version's package (Pack.romfsSelector)"""
    for ext in ('.nup:', '.nsp:'):
        k = romfs_rel.rfind(ext)
        if k >= 0:
            rest = romfs_rel[k + len(ext):]
            for sel in ('base',):
                if rest == sel or rest.startswith(sel + '/'): return sel
            if rest.startswith('update/'):
                v = rest[len('update/'):].split('/', 1)[0]
                if v.isdigit(): return f'update/{int(v)}'
            if rest.startswith('addon/'): return rest.split('/', 2)[0] + '/' + rest.split('/', 2)[1].lower()
    try: v = int(version)
    except ValueError: v = 0
    return 'base' if v == 0 else f'update/{v}'


def nacp_languages(n):
    """The game's control.nacp SupportedLanguageFlag (bit i: the NACP's i-th language, en-US first), from the .nup's meta blocks (record type 2, the control data;
    a packer from 2026-11-04 on writes every type one lower, so a type 0 record anywhere means the shifted numbers): the newest update's, else the base's; 0 unknown"""
    import nup
    def block(p):
        f = nup.PKG.unpack_from(n.toc, n.o_pkg + nup.PKG.size * p.index); moff, msize = f[9], f[10]
        if not moff or not msize or msize > 8 << 20: return b''
        with open(n.path, 'rb') as fh: fh.seek(moff); return fh.read(msize)
    def recs(b):
        o = 0
        while o + 8 <= len(b):
            t, ln = struct.unpack_from('<H', b, o)[0], struct.unpack_from('<I', b, o + 4)[0]
            if ln > len(b) - o - 8: break
            yield t, b[o + 8:o + 8 + ln]; o += 8 + ln
    base = next((p for p in n.packages if p.kind == nup.BASE), None)
    upd = max((p for p in n.packages if p.kind == nup.UPDATE), key=lambda p: p.version, default=None)
    blocks = [b for b in (block(upd) if upd else b'', block(base) if base else b'')]
    shift = 1 if any(t == 0 for b in blocks for t, _ in recs(b)) else 0
    for b in blocks:
        for t, d in recs(b):
            if t + shift == 2 and len(d) >= 0x3030:
                v = struct.unpack_from('<I', d, 0x302C)[0]
                if v: return v
    return 0


def launch(pack_dir, nup_path, data):
    import nup
    pack_dir, nup_path, data = Path(pack_dir).resolve(), Path(nup_path).resolve(), Path(data).resolve()
    rows, one = read_pack(pack_dir)
    tid = one('title_id').upper()
    for m in one('modules').split():
        if not (pack_dir / f'{m}.patched.bin').is_file(): fail(f'the build has no {m}.patched.bin: build the game again')
    if not nup_path.is_file(): fail(f'the game file {nup_path} is gone: build the game again')
    out = [f'PNL_TITLE_ID={tid}', f'PNL_NAME={one("name")}', f'PNL_VERSION={one("version")}']
    if one('romfs') == 'nsp-direct.tsv:romfs':
        sys.path.insert(0, str(ENGINE / 'dm' / 'peanuts'))
        import nsp_romfs
        m = nsp_romfs.parse_manifest(nup_path)
        if m.title_id != tid or str(m.version) != one('version') or not m.base:
            fail('Direct files do not match the build. Build the game again.')
        keys = os.environ.get('NX_KEYS')
        if not keys or not Path(keys).is_file(): fail('Select prod.keys in Settings to play direct builds.')
        addons = {idx: path for idx, (_, path) in m.aoc.items()}
        for path in [m.base, m.update, *addons.values()]:
            if path and not Path(path).is_file(): fail(f'Restore {path} or rebuild from the new location.')
        out += [f'DM_NX_KEYS={keys}', f'DM_ROMFS={m.romfs_spec()}']
        nacp = nup_path.parent / (f'updates/{m.version}' if m.version else 'base') / 'control/control.nacp'
        if nacp.is_file() and nacp.stat().st_size >= 0x3030:
            out.append(f'PNL_NACP_LANGS={struct.unpack_from("<I", nacp.read_bytes(), 0x302C)[0]:x}')
        suffix = 'nsp'
    else:
        n = nup.Nup(str(nup_path))
        sel = selector_of(one('romfs'), one('version'))
        pkg = next((p for p in n.packages if p.selector == sel), None)
        if pkg is not None and pkg.romfs == nup.NONE and sel.startswith('update/'):   # an update without a RomFS of its own: the base's
            pkg = next((p for p in n.packages if p.kind == nup.BASE), None); sel = 'base'
        if pkg is None or pkg.romfs == nup.NONE: fail(f'{nup_path.name} has no RomFS in {sel}: build the game again')
        out.append(f'DM_ROMFS={nup_path}:{sel}/romfs')
        try: out.append(f'PNL_NACP_LANGS={nacp_languages(n):x}')   # the game's languages: the launcher gives it one it has (Xenoblade Chronicles 3's European release crashed given en-US)
        except Exception: pass
        addons = {p.title_id & 0xFFF: nup_path for p in n.packages if p.kind == nup.ADDON and p.romfs != nup.NONE}
        suffix = 'nup'
    app = one('application') or tid
    out.append(f'PNL_SAVE_ID={app.upper()}')
    # the main module's whole build ID (dev.peanuts.build.GameEnv.ensureBuildId): a companion's reader module may list whole IDs and refuse the 8-byte prefix the host has
    main_id = next((v.partition('=')[2] for v in rows.get('build', []) if v.partition('=')[0] == 'main'), '')
    if len(main_id) >= 16 and all(c in '0123456789abcdefABCDEF' for c in main_id): out.append(f'PN_BUILD_ID={main_id.upper()}')
    # add-ons: DM_AOC_DIR holds <index>.nup → the .nup that has that add-on (Pack.aocLinks); the old links go first
    aoc = data / 'aoc' / tid
    aoc.mkdir(parents=True, exist_ok=True)
    for f in aoc.iterdir():
        if f.is_symlink() or f.is_file(): f.unlink()
    linked = 0
    for v in rows.get('aoc', []):
        idx, _, _rel = v.partition('\t')
        if idx.isdigit() and int(idx) in addons:
            os.symlink(str(addons[int(idx)]), str(aoc / f'{int(idx)}.{suffix}')); linked += 1
    out.append(f'DM_AOC_DIR={aoc}')
    out.append(f'PNL_ADDONS={linked}')
    # the generic host's runtime profile (android/app/build.gradle genProfiles, GenericProfile.envLines): profile.bin (a modded build's own beside the pack wins), the
    # prewarm seed, the program pairs (16 bytes a row) and the profile's program list
    prof = data / 'profiles'; prof.mkdir(parents=True, exist_ok=True)
    pbin = pack_dir / 'profile.bin'
    if not pbin.is_file():
        import gen_runtime_profile as g
        pbin = prof / f'{tid}.profile.bin'
        sys.argv = ['gen_runtime_profile.py', 'profile', tid, str(pbin)]
        try: g.main()
        except SystemExit as e:
            if e.code not in (None, 0): fail(f'no runtime profile for {tid} (gen_runtime_profile.py: {e.code})')
    seed = prof / f'{tid}.seed'
    src = ENGINE / 'dm' / 'games' / tid / 'vk_prewarm.bin'
    seed.write_bytes(src.read_bytes() if src.is_file() else b'')
    pairs, seen = bytearray(), set()
    for t in ('shader_pairs.tsv', 'pso_pairs.tsv'):
        f = ENGINE / 'dm' / 'games' / tid / t
        if not f.is_file(): continue
        for l in f.read_text(encoding='utf-8', errors='replace').splitlines():
            c = l.strip().split()
            if l.startswith('#') or len(c) < 2: continue
            if all(len(x) == 16 and all(ch in '0123456789abcdefABCDEF' for ch in x) for x in c[:2]) and (c[0] + c[1]).lower() not in seen:
                seen.add((c[0] + c[1]).lower()); pairs += bytes.fromhex(c[0] + c[1])
    pf = prof / f'{tid}.pairs'; pf.write_bytes(bytes(pairs))
    progs = ENGINE / 'dm' / 'games' / tid / 'vk_programs.bin'
    pg = prof / f'{tid}.programs'
    if progs.is_file() and progs.stat().st_size % 64 == 0: pg.write_bytes(progs.read_bytes())
    elif pg.exists(): pg.unlink()
    out += [f'DM_PROFILE_PATH={pbin}', f'DM_PROFILE_SEED={seed if seed.stat().st_size else ""}',
            f'DM_PROFILE_PAIRS={pf if pairs else ""}', f'DM_PROFILE_PROGRAMS={pg if pg.is_file() else ""}']
    print('\n'.join(out))


def probe_nup(path):
    import nup
    n = nup.Nup(path)
    base = next((p for p in n.packages if p.kind == nup.BASE), None)
    upd = max((p for p in n.packages if p.kind == nup.UPDATE), key=lambda p: p.version, default=None)
    main = base or upd or n.packages[0]
    app = main.title_id & ~0xFFF if main.kind != nup.ADDON else (main.title_id - 0x1000) & ~0xFFF
    print(f'title {main.title_id:016X}')
    print(f'app {app:016X}')
    print(f'version {upd.version if upd else (base.version if base else 0)}')
    print(f'addons {sum(1 for p in n.packages if p.kind == nup.ADDON)}')
    name = Path(path).name
    for tag in ('[', '.nup'):
        k = name.find(tag)
        if k > 0: name = name[:k]
    print(f'name {name.strip()}')


def catalog(src, dst):
    d = json.loads(Path(src).read_text(encoding='utf-8'))
    lines = []
    for gm in d.get('games', []):
        builds = ','.join(f'{b.get("display") or b.get("number")}={b.get("number")}' for b in gm.get('builds', []))
        name = gm.get('name', '').replace('\t', ' ')
        lines.append('\t'.join([gm['title_id'].upper(), name, builds, '1' if gm.get('companion') else '0']))
    Path(dst).write_text('# title id\tname\tbuilds (display=version number)\tcompanion\n' + '\n'.join(lines) + '\n', encoding='utf-8')
    print(f'{len(lines)} games')


# ---- mod ports (the game's profile: dm/games/<title id>/mod_ports/<port>.tsv; Peanuts Native's ModPort, run by builder/modport/PnlModPort.java) ----
def _glob(g):
    import re
    out, i = '', 0
    while i < len(g):
        if g[i] == '*' and i + 1 < len(g) and g[i + 1] == '*': out += '.*'; i += 2; continue
        out += '[^/]*' if g[i] == '*' else re.escape(g[i]); i += 1
    return re.compile(out)


def _recipe_rows(path):
    rows = []
    for line in path.read_text(encoding='utf-8').splitlines():
        l = line.split('#', 1)[0].replace('\r', '')
        if l.strip(): rows.append([c.strip() for c in l.split('\t')])
    return rows


def _mod_files(root):
    out = []
    for dp, _, fns in os.walk(root):
        for f in fns: out.append(Path(dp, f).relative_to(root).as_posix())
    return out


def find_port(tid, root):
    """The game's mod port whose every match row the mod (its root: the folder with romfs/) has; None: none"""
    d = ENGINE / 'dm' / 'games' / tid / 'mod_ports'
    if not d.is_dir(): return None
    files = _mod_files(root)
    for r in sorted(d.glob('*.tsv')):
        ms = [c[1] for c in _recipe_rows(r) if c[0] == 'match' and len(c) > 1]
        if ms and all(any(f == m or f.startswith(m.rstrip('/') + '/') for f in files) for m in ms): return r
    return None


def game_files_for_port(recipe, root, game_nup, out):
    """The files of the game's RomFS the port reads (the archives its rows edit, message archives for songs, gamefile rows, the extra tracks' sound
    banks), out of the game's .nup (its newest update with a RomFS, else the base) into out at their RomFS paths. False: no game file to read"""
    import nup
    if not game_nup or not Path(game_nup).is_file(): return False
    n = nup.Nup(str(game_nup))
    upd = max((p for p in n.packages if p.kind == nup.UPDATE and p.romfs != nup.NONE), key=lambda p: p.version, default=None)
    sel = f'update/{upd.version}' if upd else 'base'
    rows, files = _recipe_rows(recipe), _mod_files(root)
    want = set()
    edits = [_glob(c[1]) for c in rows if c[0] in ('text', 'texture', 'newtexture', 'frame', 'pane', 'textpane', 'member') and len(c) > 1]
    songs = any(c[0] == 'song' for c in rows)
    import re
    for f in files:
        if any(g.fullmatch(f) for g in edits) or (songs and re.fullmatch(r'romfs/UI/[A-Za-z]{4}/message\.sarc', f)): want.add(f[len('romfs/'):])
    for c in rows:
        if c[0] == 'gamefile' and len(c) > 1: want.add(c[1])
        if c[0] == 'track' and len(c) > 4:
            b = c[4]; want |= {f'Course/{b}/Course_{b}.barslist', f'Course/{b}/Course_{b}.bars', f'Course/{b}/Course.bars'}
    got = 0
    for w in sorted(want):
        try: k = n.node(f'{sel}/romfs/{w}')
        except FileNotFoundError: continue
        if n.is_dir(k): continue
        t = Path(out) / w; t.parent.mkdir(parents=True, exist_ok=True)
        with n.open(k) as f, open(t, 'wb') as o:
            while True:
                b = f.read(1 << 20)
                if not b: break
                o.write(b)
        got += 1
    print(f'port_game_files={got} ({sel})')
    return True


def run_port(recipe, root, dst, game_dir):
    import subprocess
    usr = ENGINE.parent.parent.parent   # AppDir/usr (engine: usr/share/peanuts-native/engine)
    java = os.environ.get('PNL_JAVA') or str(usr / 'lib' / 'jre' / 'bin' / 'java')
    jar = os.environ.get('PNL_MODPORT_JAR') or str(ENGINE.parent / 'modport.jar')
    if not Path(java).is_file() or not Path(jar).is_file(): fail('this build has no mod port runner (Java): update Peanuts Native')
    r = subprocess.run([java, '-Xmx1g', '-cp', jar, 'dev.peanuts.mods.PnlModPort', str(recipe), str(root), str(dst), str(game_dir) if game_dir else '-'],
                       capture_output=True, text=True)
    name = None
    for l in r.stdout.splitlines():
        if l.startswith('error: '): fail('the mod port: ' + l[7:])
        if l.startswith('name='): name = l[5:]
    if r.returncode != 0 or not name: fail('the mod port did not finish: ' + (r.stdout + r.stderr).strip()[-400:])
    return name


def import_mod(tid, src, dest_root, name=None, game_nup=None):
    import re, shutil, tempfile, zipfile
    tid, src, dest_root = tid.upper(), Path(src), Path(dest_root)
    kinds_wanted = ('romfs', 'exefs', 'exefs_patches', 'cheats')
    with tempfile.TemporaryDirectory(dir=str(dest_root.parent) if dest_root.parent.is_dir() else None) as tmp:
        root = src
        if src.is_file():
            if not zipfile.is_zipfile(src): fail('this file is not a .zip; unpack the mod and pick its folder instead (.7z and .rar are not read)')
            with zipfile.ZipFile(src) as z:
                for i in z.infolist():
                    n = i.filename
                    if n.startswith('/') or '\\' in n or any(part == '..' for part in n.split('/')): fail(f'unsafe path in the zip: {n}')
                    if (i.external_attr >> 16) & 0o170000 == 0o120000: fail(f'the zip holds a link: {n}')
                z.extractall(tmp)
            root = Path(tmp)
        elif not src.is_dir(): fail(f'{src} is not there')
        found = {}
        for dirpath, dirnames, _ in os.walk(root):
            depth = len(Path(dirpath).relative_to(root).parts)
            if depth > 7: dirnames[:] = []; continue
            for d in list(dirnames):
                k = d.lower()
                if k in kinds_wanted and k not in found:
                    p = Path(dirpath) / d
                    parts = [x.upper() for x in p.relative_to(root).parts]
                    other = [x for x in parts if re.fullmatch(r'0100[0-9A-F]{12}', x) and x != tid]
                    if other: fail(f'this mod is for another game ({other[0]}), not {tid}')
                    found[k] = p
            dirnames[:] = [d for d in dirnames if d.lower() not in kinds_wanted]
        if not found:
            fail('no romfs, exefs or cheats folder in it. A mod has one of these, for example MyMod/romfs/... or atmosphere/contents/' + tid + '/romfs/...')
        # a mod the game's profile has a port for (CTGP Deluxe for Mario Kart 8 Deluxe): installed as the port lays it out, without its code
        port = find_port(tid, found['romfs'].parent) if 'romfs' in found else None
        if port:
            proot = found['romfs'].parent
            gdir = Path(tmp) / '.game'
            have_game = game_files_for_port(port, proot, game_nup, gdir)
            if not have_game: print("warning: no game file to read: the port's names and pictures stay out (import the mod again after building the game)")
            dest_root.mkdir(parents=True, exist_ok=True)
            pname = [c[1] for c in _recipe_rows(port) if c[0] == 'name'][0]
            nm = re.sub(r'[^A-Za-z0-9 ._()+-]', '_', name or pname).strip(' .') or 'Mod'
            dst = dest_root / nm; i = 2
            while dst.exists(): dst = dest_root / f'{nm} ({i})'; i += 1
            part = dest_root / (dst.name + '.partial')
            shutil.rmtree(part, ignore_errors=True); part.mkdir()
            try: run_port(port, proot, part, gdir if have_game else None)
            except SystemExit: shutil.rmtree(part, ignore_errors=True); raise
            part.rename(dst)
            print(f'name={dst.name}')
            print('kinds=romfs')
            print(f'port={port.stem}')
            return
        if not name:
            name = src.stem if src.is_file() else src.name
            if name.lower() in ('romfs', 'exefs', 'contents', 'atmosphere', tid.lower()): name = 'Mod'
        name = re.sub(r'[^A-Za-z0-9 ._()+-]', '_', name).strip(' .') or 'Mod'
        dest_root.mkdir(parents=True, exist_ok=True)
        dst = dest_root / name; i = 2
        while dst.exists(): dst = dest_root / f'{name} ({i})'; i += 1
        part = dest_root / (dst.name + '.partial')
        shutil.rmtree(part, ignore_errors=True); part.mkdir()
        for k, p in found.items(): shutil.copytree(p, part / k, symlinks=False)
        part.rename(dst)
    print(f'name={dst.name}')
    print('kinds=' + ','.join(k for k in kinds_wanted if k in found))


def extract(nup_path, inner, out):
    import nup
    n = nup.Nup(str(nup_path))
    try: k = n.node(inner)
    except FileNotFoundError as e: fail(f'{inner}: not in {Path(nup_path).name} ({e.strerror})')
    if n.is_dir(k): fail(f'{inner} is a folder')
    with n.open(k) as f, open(out, 'wb') as o:
        while True:
            b = f.read(1 << 20)
            if not b: break
            o.write(b)
    print(f'wrote {out} ({Path(out).stat().st_size} bytes)')


def pchtxt(src, out_dir):
    import re
    bid, shift, enabled, le, recs = None, 0, False, False, []
    for n, raw in enumerate(Path(src).read_text(encoding='utf-8', errors='replace').splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith('#'): continue
        low = line.lower()
        if low.startswith('@nsobid-'): bid = re.sub(r'[^0-9a-fA-F]', '', line[8:]).upper(); continue
        if low.startswith('@flag'):
            f = line.split()
            if len(f) >= 3 and f[1].lower() == 'offset_shift': shift = int(f[2], 0)
            continue
        if low.startswith('@little-endian'): le = True; continue
        if low.startswith('@big-endian'): le = False; continue
        if low.startswith('@enabled'): enabled = True; continue
        if low.startswith('@disabled') or low.startswith('@stop'): enabled = False; continue
        if line.startswith('@') or line.startswith('//'): continue
        if not enabled: continue
        m = re.match(r'([0-9A-Fa-f]{1,8})\s+("(?:[^"\\]|\\.)*"|[0-9A-Fa-f]+)', line)
        if not m: fail(f'{src}:{n}: not a patch line: {raw}')
        off = int(m.group(1), 16) + shift
        v = m.group(2)
        if v.startswith('"'):
            data = bytes(v[1:-1], 'utf-8').decode('unicode_escape').encode('latin-1')
        else:
            if len(v) % 2: fail(f'{src}:{n}: odd number of hex digits: {v}')
            data = bytes.fromhex(v)
            if le: data = data[::-1]
        recs.append((off, data))
    if not bid: fail(f'{src}: no @nsobid- line (which module build it is for)')
    out = Path(out_dir); out.mkdir(parents=True, exist_ok=True)
    body = bytearray(b'IPS32')
    for off, data in recs:
        for i in range(0, len(data), 0xFFFF):
            chunk = data[i:i + 0xFFFF]
            body += struct.pack('>IH', off + i, len(chunk)) + chunk
    body += b'EEOF'
    dst = out / f'{bid}.ips'   # one folder per .pchtxt: Atmosphère's rule matches the file by its name (the build ID) alone
    dst.write_bytes(bytes(body))
    print(f'ips={dst} records={len(recs)} build={bid}')


# ---- Eden Duo companion modules built only for Android: made loadable on Linux (libpnl_bionic.so stands in for bionic) ----
BIONIC_NEEDS = {'libc.so', 'libm.so', 'libdl.so', 'liblog.so'}


def android_module_to_linux(data):
    """An android-arm64-v8a module (a bionic shared library): its libc / libm / libdl / liblog needs become "libc.so" (libpnl_bionic.so's soname)
    and every symbol version it asks for becomes "LIBC" (the one version libpnl_bionic.so defines). Nothing else in the file changes."""
    b = bytearray(data)
    if b[:4] != b'\x7fELF' or b[4] != 2 or b[5] != 1: fail('the Android module is not a 64-bit little-endian ELF file')
    e_type, e_machine = struct.unpack_from('<HH', b, 16)
    if e_type != 3 or e_machine != 183: fail('the Android module is not an arm64 shared library')
    phoff, = struct.unpack_from('<Q', b, 32); phentsize, phnum = struct.unpack_from('<HH', b, 54)
    loads, dyn = [], None
    for i in range(phnum):
        p_type, _flags, off, vaddr, _pa, filesz = struct.unpack_from('<IIQQQQ', b, phoff + i * phentsize)
        if p_type == 1: loads.append((vaddr, off, filesz))
        if p_type == 2: dyn = (off, filesz)
    if dyn is None: fail('the Android module has no dynamic section')

    def at(va):
        for v, o, n in loads:
            if v <= va < v + n: return o + va - v
        fail(f'the Android module: address {va:#x} is outside its file')
    tags = []
    for i in range(dyn[1] // 16):
        t, v = struct.unpack_from('<qQ', b, dyn[0] + i * 16)
        if t == 0: break
        tags.append((t, v))
    d = {}
    for t, v in tags: d.setdefault(t, v)
    for t, name in ((0x6000000f, 'packed relocations (DT_ANDROID_REL)'), (0x60000011, 'packed relocations (DT_ANDROID_RELA)'), (0x6fffe000, 'packed relocations (DT_ANDROID_RELR)')):
        if t in d: fail(f'the Android module uses {name}, which Linux cannot load')
    strtab, strsz = at(d[5]), d[10]

    def s_at(o):
        e = b.index(0, strtab + o); return b[strtab + o:e].decode('latin-1')

    def put(o, text):   # a string rewritten in place, padded with NULs to its old length
        old = len(s_at(o)); nb = text.encode() + b'\0' * (old - len(text) + 1)
        if len(text) > old: fail(f'cannot rename {s_at(o)!r} to {text!r}')
        b[strtab + o:strtab + o + old + 1] = nb
    renamed = set()
    for t, v in tags:
        if t != 1: continue
        n = s_at(v)
        if n == 'libc.so' or v in renamed: continue
        if n not in BIONIC_NEEDS: fail(f'the Android module needs {n}, which has no Linux stand-in (only libc, libm, libdl and liblog do)')
        put(v, 'libc.so'); renamed.add(v)
    if 0x6ffffffe in d:   # DT_VERNEED: files → libc.so, versions → LIBC
        def elf_hash(name):
            h = 0
            for ch in name.encode():
                h = ((h << 4) + ch) & 0xffffffff; g = h & 0xf0000000
                if g: h ^= g >> 24
                h &= ~g & 0xffffffff
            return h
        vn, libc_name = at(d[0x6ffffffe]), None
        for _ in range(d.get(0x6fffffff, 0)):
            _ver, cnt, vfile, vaux, vnext = struct.unpack_from('<HHIII', b, vn)
            f = s_at(vfile)
            if f != 'libc.so':
                if f not in BIONIC_NEEDS: fail(f'the Android module asks for versions of {f}')
                put(vfile, 'libc.so')
            a = vn + vaux
            for _ in range(cnt):
                _h, flags, other, vname, anext = struct.unpack_from('<IHHII', b, a)
                if libc_name is None:
                    if s_at(vname) != 'LIBC': put(vname, 'LIBC')
                    libc_name = vname
                struct.pack_into('<IHHII', b, a, elf_hash('LIBC'), flags, other, libc_name, anext)
                if not anext: break
                a += anext
            if not vnext: break
            vn += vnext
    return bytes(b)


def convert_android_module(pkg_dir, man, tid):
    """modules/linux-aarch64/<tid>.so made from the package's android-arm64-v8a module, and named in dualscreen/manifest.json"""
    import hashlib
    libs = (man.get('module') or {}).get('libraries', {})
    src = libs.get('android-arm64-v8a', {}).get('path')
    if not src: return False
    data = (pkg_dir / 'dualscreen' / src).read_bytes()
    out = android_module_to_linux(data)
    rel = f'modules/linux-aarch64/{Path(src).name}'
    dst = pkg_dir / 'dualscreen' / rel
    dst.parent.mkdir(parents=True, exist_ok=True); dst.write_bytes(out)
    libs['linux-aarch64'] = {'path': rel, 'sha256': hashlib.sha256(out).hexdigest(), 'converted_from': 'android-arm64-v8a'}
    (pkg_dir / 'dualscreen' / 'manifest.json').write_text(json.dumps(man, indent=2) + '\n', encoding='utf-8')
    return True


def import_dsmod(zpath, dest_root):
    import re, shutil, zipfile
    dest_root = Path(dest_root)
    with zipfile.ZipFile(zpath) as z:
        names = z.namelist()
        if len(names) > 20000: fail('this package has too many files')
        total = 0
        for i in z.infolist():
            n = i.filename
            if n.startswith('/') or '\\' in n or any(part == '..' for part in n.split('/')): fail(f'unsafe path in the package: {n}')
            if (i.external_attr >> 16) & 0o170000 == 0o120000: fail(f'the package holds a link: {n}')
            total += i.file_size
        if total > 2 << 30: fail('this package is too large')
        if 'package.json' not in names or 'dualscreen/manifest.json' not in names:
            fail('this is not an Eden Duo companion package (no package.json and dualscreen/manifest.json)')
        pj = json.loads(z.read('package.json').decode('utf-8'))
        if pj.get('type') != 'dual-screen-mod': fail('package.json is not a dual-screen package')
        tid = str(pj.get('title_id', '')).upper()
        if not re.fullmatch(r'[0-9A-F]{16}', tid): fail('the package has no valid title ID')
        man = json.loads(z.read('dualscreen/manifest.json').decode('utf-8'))
        if str(man.get('title_id', tid)).upper() != tid: fail('the package and its manifest name different games')
        libs = (man.get('module') or {}).get('libraries', {})
        convert = bool(man.get('module')) and 'linux-aarch64' not in libs
        if convert and 'android-arm64-v8a' not in libs:
            fail('this package needs a native reader module and has none for Linux on ARM (linux-aarch64) or Android (android-arm64-v8a) to convert')
        dest_root.mkdir(parents=True, exist_ok=True)
        tmp, dst, old = dest_root / (tid + '.new'), dest_root / tid, dest_root / (tid + '.old')
        shutil.rmtree(tmp, ignore_errors=True); shutil.rmtree(old, ignore_errors=True)
        z.extractall(tmp)
    if convert:
        try:
            convert_android_module(tmp, man, tid)
        except SystemExit:
            shutil.rmtree(tmp, ignore_errors=True); raise
        print('converted=android-arm64-v8a')
    if dst.exists(): dst.rename(old)
    tmp.rename(dst)
    shutil.rmtree(old, ignore_errors=True)
    print(f'title_id={tid}')
    print(f'name={pj.get("name", "")}')


# ---------- saves: from and to Eden (and its relatives), as zips, and the backups made before each import ----------
# Eden keeps a game's save in <eden data>/nand/user/save/0000000000000000/<user ID, 32 hex>/<title ID>/: the files the game wrote, as they are, the same files
# Peanuts' DM_SAVE folder holds. The all-zero user ID holds a game's device save (Peanuts: <save>_device). Ryujinx keeps saves another way and is not read.
SAVE_EMUS = ('eden', 'citron', 'sudachi', 'suyu', 'yuzu', 'torzu')

def _emu_roots():
    home = Path.home(); out = []
    for e in SAVE_EMUS:
        out.append((e, home / '.local/share' / e))
        for v in (home / '.var/app').glob(f'*{e}*') if (home / '.var/app').is_dir() else []:
            out.append((e + ' (Flatpak)', v / 'data' / e))
    extra = os.environ.get('PNL_EDEN_DIRS', '')
    for d in extra.split(':'):
        if d: out.append(('custom', Path(d)))
    for media in (Path('/run/media'), Path('/var/media'), Path('/media')):   # an Eden folder kept on an SD card ("user" beside a portable AppImage)
        if media.is_dir():
            for u in list(media.glob('*/*/user')) + list(media.glob('*/user')) + list(media.glob('*/*/*/user')):
                if (u / 'nand/user/save').is_dir(): out.append(('portable', u))
    return out

def _newest(d):
    t = d.stat().st_mtime
    for f in d.rglob('*'):
        try: t = max(t, f.stat().st_mtime)
        except OSError: pass
    return t

def saves_emu(tid):
    tid = tid.upper(); seen = set()
    for emu, root in _emu_roots():
        base = root / 'nand/user/save/0000000000000000'
        if not base.is_dir(): continue
        for u in base.iterdir():
            d = u / tid
            if not d.is_dir() or not any(d.iterdir()): continue
            r = str(d.resolve())
            if r in seen: continue
            seen.add(r)
            kind = 'device' if set(u.name) <= {'0'} else 'main'
            print(f'{kind}\t{d}\t{emu}\t{int(_newest(d))}')

def _unpacked(src, tmp):
    """The folder to take a save from: src itself, or a zip unpacked into tmp; a zip of a single top folder (or a chain of them) is that folder"""
    src = Path(src)
    if src.is_file():
        import zipfile
        with zipfile.ZipFile(src) as z:
            for n in z.namelist():
                q = Path(n)
                if q.is_absolute() or '..' in q.parts or '\\' in n: fail(f'{src.name}: an entry outside the zip ({n})')
            z.extractall(tmp)
        src = Path(tmp)
    while True:
        kids = [k for k in src.iterdir() if k.name not in ('__MACOSX', '.DS_Store')]
        dirs = [k for k in kids if k.is_dir()]
        if len(kids) == 1 and dirs and not dirs[0].name.endswith('_device'): src = dirs[0]; continue
        return src

def _layout(src):
    """(main, device) folders in an unpacked save: a Peanuts export (<tid>/ and <tid>_device/, or main/ and device/), else the folder itself as the main save"""
    kids = {k.name: k for k in src.iterdir() if k.is_dir()}
    files = [k for k in src.iterdir() if k.is_file()]
    if 'main' in kids and not files: return kids['main'], kids.get('device')
    dev = [k for n, k in kids.items() if n.endswith('_device')]
    if dev and not files:
        m = kids.get(dev[0].name[:-7])
        if m: return m, dev[0]
    return src, None

def _backup(data, tid, why):
    import time
    saves = Path(data) / 'saves'; b = Path(data) / 'save-backups' / tid / (time.strftime('%Y%m%d-%H%M%S') + '-' + why)
    took = False
    for name, sub in ((tid, 'main'), (tid + '_device', 'device')):
        d = saves / name
        if d.is_dir() and any(d.iterdir()):
            b.mkdir(parents=True, exist_ok=True); shutil.copytree(d, b / sub); took = True
    return b if took else None

def _replace(src, dst):
    dst = Path(dst); new = dst.with_name(dst.name + '.importing')
    shutil.rmtree(new, ignore_errors=True); shutil.copytree(src, new)
    for leftover in (dst.with_name(dst.name + '.work'), dst.with_name(dst.name + '.new')): shutil.rmtree(leftover, ignore_errors=True)
    old = dst.with_name(dst.name + '.old'); shutil.rmtree(old, ignore_errors=True)
    if dst.exists(): dst.rename(old)
    new.rename(dst); shutil.rmtree(old, ignore_errors=True)

def save_import(tid, data, src, device_src=None):
    import tempfile
    tid = tid.upper(); saves = Path(data) / 'saves'; saves.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=data) as tmp:
        root = _unpacked(src, tmp)
        main, dev = _layout(root)
        if device_src: dev = Path(device_src)
        if not any(main.iterdir()): fail('that save is empty')
        b = _backup(data, tid, 'before-import')
        _replace(main, saves / tid)
        if dev and dev.is_dir() and any(dev.iterdir()): _replace(dev, saves / (tid + '_device'))
    n = sum(1 for f in (saves / tid).rglob('*') if f.is_file())
    print(f'files={n}')
    if b: print(f'backup={b}')

def save_export(tid, data, out):
    """A zip of the save: <tid>/ (the files, as Eden keeps them) and <tid>_device/ when there is a device save. out: a .zip, or an emulator's save folder"""
    import zipfile
    tid = tid.upper(); saves = Path(data) / 'saves'; main = saves / tid
    if not main.is_dir() or not any(main.iterdir()): fail('this game has no save yet: play it first')
    out = Path(out)
    if out.suffix.lower() == '.zip':
        out.parent.mkdir(parents=True, exist_ok=True); tmp = out.with_name(out.name + '.part')
        with zipfile.ZipFile(tmp, 'w', zipfile.ZIP_DEFLATED) as z:
            for d in (main, saves / (tid + '_device')):
                if d.is_dir():
                    for f in sorted(d.rglob('*')):
                        if f.is_file(): z.write(f, f'{d.name}/{f.relative_to(d)}')
        tmp.rename(out); print(f'out={out}'); return
    # straight into an emulator's save folder (…/<user ID>/<tid>): what was there is kept beside it as <tid>.peanuts-backup-<time>
    import time
    if out.name.upper() != tid: fail(f'{out} is not a save folder of {tid}')
    if out.exists():
        keep = out.with_name(out.name + '.peanuts-backup-' + time.strftime('%Y%m%d-%H%M%S')); shutil.copytree(out, keep); print(f'backup={keep}')
    _replace(main, out)
    dev = saves / (tid + '_device')
    if dev.is_dir() and any(dev.iterdir()):
        zero = out.parent.parent / ('0' * 32) / out.name
        if zero.exists():
            keep = zero.with_name(zero.name + '.peanuts-backup-' + time.strftime('%Y%m%d-%H%M%S')); shutil.copytree(zero, keep)
        zero.parent.mkdir(parents=True, exist_ok=True); _replace(dev, zero)
    print(f'out={out}')

def save_backups(tid, data):
    b = Path(data) / 'save-backups' / tid.upper()
    if b.is_dir():
        for d in sorted(b.iterdir(), reverse=True):
            if (d / 'main').is_dir(): print(f'{d}\t{d.name}')


STEAM_DEFAULT_ACCENT = '#1a9fff'   # Steam's own fallback for var(--gpColor-Blue) (steamui)


def steam_accent():
    """Settings › Colours › Steam: Steam's accent, from the first gamepad UI page its debugging port lists (stdlib only: a minimal WebSocket client)."""
    import base64, re, socket, urllib.request
    js = ("(()=>{const e=document.createElement('div');e.style.color='var(--gpColor-Blue, " + STEAM_DEFAULT_ACCENT + ")';"
          "(document.body||document.documentElement).appendChild(e);const c=getComputedStyle(e).color;e.remove();return c})()")
    def ask(ws_url):
        hostport, path = ws_url.split('://', 1)[1].split('/', 1)
        host, port = hostport.rsplit(':', 1)
        with socket.create_connection((host, int(port)), timeout=1.5) as s:
            key = base64.b64encode(os.urandom(16)).decode()
            s.sendall(f'GET /{path} HTTP/1.1\r\nHost: {hostport}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                      f'Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n'.encode())
            buf = b''
            while b'\r\n\r\n' not in buf:
                c = s.recv(4096)
                if not c: return None
                buf += c
            if b' 101 ' not in buf.split(b'\r\n', 1)[0]: return None
            rest = buf.split(b'\r\n\r\n', 1)[1]
            def exact(n):
                nonlocal rest
                while len(rest) < n:
                    c = s.recv(65536)
                    if not c: raise OSError('closed')
                    rest += c
                out, rest = rest[:n], rest[n:]
                return out
            msg = json.dumps({'id': 1, 'method': 'Runtime.evaluate', 'params': {'expression': js, 'returnByValue': True}}).encode()
            mask = os.urandom(4); n = len(msg)
            head = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack('>H', n))
            s.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(msg)))
            for _ in range(50):
                b0, b1 = exact(2); n = b1 & 0x7f
                if n == 126: n = struct.unpack('>H', exact(2))[0]
                elif n == 127: n = struct.unpack('>Q', exact(8))[0]
                data = exact(n)
                if b0 & 0x0f != 1: continue
                r = json.loads(data)
                if r.get('id') == 1: return r.get('result', {}).get('result', {}).get('value')
        return None
    colour = None
    try:
        pages = json.load(urllib.request.urlopen('http://localhost:8080/json', timeout=1.5))
        rank = lambda p: 0 if p.get('title') == 'Steam Big Picture Mode' else 1 if p.get('title', '').startswith('QuickAccess') else 2 if p.get('title') == 'SharedJSContext' else 9
        for p in sorted((p for p in pages if p.get('webSocketDebuggerUrl') and rank(p) < 9), key=rank):
            v = ask(p['webSocketDebuggerUrl'])
            m = re.match(r'rgba?\(\s*(\d+)[ ,]+(\d+)[ ,]+(\d+)', v or '')
            if m: colour = '#%02x%02x%02x' % tuple(min(255, int(x)) for x in m.groups()); break
    except (OSError, ValueError):
        pass
    print(colour or STEAM_DEFAULT_ACCENT)


def main():
    a = sys.argv[1:]
    if len(a) == 4 and a[0] == 'launch': return launch(a[1], a[2], a[3])
    if len(a) == 2 and a[0] == 'probe-nup': return probe_nup(a[1])
    if len(a) == 3 and a[0] == 'catalog': return catalog(a[1], a[2])
    if len(a) == 3 and a[0] == 'import-dsmod': return import_dsmod(a[1], a[2])
    if len(a) == 4 and a[0] == 'extract': return extract(a[1], a[2], a[3])
    if len(a) == 3 and a[0] == 'pchtxt': return pchtxt(a[1], a[2])
    if len(a) == 2 and a[0] == 'saves-emu': return saves_emu(a[1])
    if a == ['steam-accent']: return steam_accent()
    if len(a) in (4, 5) and a[0] == 'save-import': return save_import(*a[1:])
    if len(a) == 4 and a[0] == 'save-export': return save_export(a[1], a[2], a[3])
    if len(a) == 3 and a[0] == 'save-backups': return save_backups(a[1], a[2])
    if len(a) >= 4 and a[0] == 'import-mod':
        g = a.index('--game') if '--game' in a else -1
        gn = a[g + 1] if g > 0 and g + 1 < len(a) else None
        rest = a[1:g] if g > 0 else a[1:]
        return import_mod(rest[0], rest[1], rest[2], rest[3] if len(rest) > 3 else None, gn)
    sys.exit(__doc__)


if __name__ == '__main__':
    try:
        main()
    except SystemExit:
        raise
    except Exception as e:   # the launcher shows the line
        fail(f'{type(e).__name__}: {e}')
