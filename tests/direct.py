"""Run with python3 tests/direct.py <upstream tree> <direct_test executable>."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

upstream, fixture = map(Path, sys.argv[1:])
helper = Path(__file__).resolve().parents[1] / 'builder/pnl_tool.py'
with tempfile.TemporaryDirectory(prefix='direct test ') as d:
    root = Path(d)
    subprocess.run([fixture, '--export-fixture', root], check=True)
    pack = root / 'pack'
    pack.mkdir()
    (pack / 'profile.bin').touch()
    (pack / 'main.patched.bin').touch()
    tid = '0100AAAA0000B000'
    (pack / 'pack.tsv').write_text(
        f'format\t1\ntarget\tandroid\ntitle_id\t{tid}\nversion\t131072\n'
        'modules\tmain\nromfs\tnsp-direct.tsv:romfs\naoc\t1\tnsp-direct.tsv:aoc/1\n')
    env = dict(os.environ, NX_KEYS=str(root / 'prod.keys'),
               PYTHONPATH=os.pathsep.join(str(upstream / p) for p in ('dm/tools', 'dm/peanuts')))
    # This pack has its own runtime profile.
    def launch(kind, error=None):
        result = subprocess.run([sys.executable, helper, 'launch', pack,
                                 root / ('direct_' + kind) / 'nsp-direct.tsv', root],
                                env=env, text=True, capture_output=True)
        if error:
            assert result.returncode and error in result.stdout, result
            return
        assert result.returncode == 0, result
        return dict(line.split('=', 1) for line in result.stdout.splitlines())

    values = launch('plain')
    assert values['DM_NX_KEYS'] == env['NX_KEYS']
    assert values['DM_ROMFS'] == f'nsp:{root}/plain-base.nsp|{root}/plain-update.nsp'
    link = root / 'aoc' / tid / '1.nsp'
    assert link.samefile(root / 'dlc1.nsp')
    assert launch('card')['DM_ROMFS'] == f'nsp:{root}/card-base.xci|{root}/card-update.nsp'
    assert not link.is_symlink()
    (root / 'plain-update.nsp').unlink()
    launch('plain', 'plain-update.nsp')
    del env['NX_KEYS']
    launch('card', 'prod.keys')
    assert not list(root.rglob('*.nup'))
