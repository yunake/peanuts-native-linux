"""Per-run telemetry and reversible CPU/GPU tuning for the experimental launcher.

Run as a systemd user service outside Steam's process group. Only use sysfs
permissions already granted by the OS. Never raise a device's frequency ceiling.
"""
import os
from pathlib import Path
import select
import signal
import socket
import sys
import time


def devices(root):
    for path in sorted((root / 'devices/system/cpu/cpufreq').glob('policy*')):
        yield path, 'scaling_'
    for path in sorted((root / 'class/devfreq').glob('*')):
        if any(key in path.name.lower() for key in ('gpu', 'kgsl', 'adreno', 'mali', 'panfrost')):
            yield path, ''


def read(path):
    return path.read_text().strip()


def settings(devs):
    for path, prefix in devs:
        yield path / (prefix + 'governor'), 'performance'
        yield path / (prefix + 'min_freq'), read(path / (prefix + 'max_freq'))


def write_checked(path, value):
    # Linux applies some cpufreq policy writes asynchronously.
    path.write_text(value + '\n')
    for _ in range(50):
        if read(path) == value:
            return
        time.sleep(.01)
    raise RuntimeError(f'{path} did not accept {value}')


def apply(devs, changes):
    if {prefix for _, prefix in devs} != {'scaling_', ''}:
        raise RuntimeError('CPU and GPU policies required')
    for path, target in settings(devs):
        old = read(path)
        if old != target:
            changes.append((path, old, target))
            write_checked(path, target)


def restore(changes, log):
    for path, old, target in reversed(changes):
        try:
            # A power profile selected during play takes precedence.
            if read(path) == target:
                write_checked(path, old)
        except (OSError, RuntimeError) as exc:
            log(f'restore_error={exc}')


def sample(devs, fans):
    values = []
    for path, prefix in devs:
        try:
            fields = [read(path / (prefix + name)) for name in ('governor', 'min_freq', 'max_freq', 'cur_freq')]
            values.append(path.name + '=' + ','.join(fields))
        except OSError:
            values.append(path.name + '=unavailable')
    for fan in fans:
        try:
            values.append(f'{fan.parent.name}_rpm={read(fan)}')
        except OSError:
            pass
    return ' '.join(values)


def supervise(pid, mode, output, lease):
    stop = False

    def terminate(*_):
        nonlocal stop
        stop = True

    signal.signal(signal.SIGTERM, terminate)
    signal.signal(signal.SIGINT, terminate)
    poll = select.poll()
    poll.register(os.pidfd_open(pid), select.POLLIN)
    root = Path('/sys')
    devs = list(devices(root))
    fans = sorted((root / 'class/hwmon').glob('hwmon*/fan1_input'))
    start = time.monotonic()

    def log(msg):
        try:
            print(f'[device] elapsed={time.monotonic() - start:.2f} {msg}', file=output, flush=True)
        except OSError:
            pass  # Logging failures must never interrupt rollback.

    changes = []
    try:
        log('before ' + sample(devs, fans))
        if mode == 'max':
            apply(devs, changes)
        log('start ' + sample(devs, fans))
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as sock:
            sock.sendto(b'READY=1', os.environ['NOTIFY_SOCKET'].replace('@', '\0', 1))
        next_sample = start + 1
        while not stop and lease.exists() and not poll.poll(250):
            if time.monotonic() >= next_sample:
                log(sample(devs, fans))
                next_sample = time.monotonic() + 1
    except Exception as exc:
        log(f'error={exc}')
        raise
    finally:
        restore(changes, log)
        log('end ' + sample(devs, fans))
        lease.unlink(missing_ok=True)


if __name__ == '__main__':
    with open(sys.argv[3], 'a') as output:
        supervise(int(sys.argv[1]), sys.argv[2], output, Path(sys.argv[4]))
