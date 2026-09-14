"""Flash a prepared Intel HEX using LinkServer, without West or a build."""
# SPDX-License-Identifier: Apache-2.0
import hashlib
from pathlib import Path
import shlex
import shutil
import subprocess


def validate_hex(path: Path) -> str:
    if path.suffix.lower() != '.hex' or not path.is_file():
        raise ValueError('Select an existing Intel HEX (.hex) file')
    with path.open('rb') as source:
        raw = source.read(16 * 1024 * 1024 + 1)
    if len(raw) > 16 * 1024 * 1024:
        raise ValueError('HEX exceeds the 16 MiB input limit')
    eof = False
    data_bytes = 0
    for number, line in enumerate(raw.splitlines(), 1):
        line = line.strip()
        if not line:
            continue
        try:
            if eof or not line.startswith(b':'):
                raise ValueError()
            record = bytes.fromhex(line[1:].decode('ascii'))
            if (len(line) != 1 + len(record) * 2 or len(record) < 5 or
                    len(record) != record[0] + 5 or sum(record) & 255):
                raise ValueError()
            size, kind = record[0], record[3]
            if kind == 0:
                data_bytes += size
            elif kind in (1, 2, 3, 4, 5):
                if size != {1: 0, 2: 2, 3: 4, 4: 2, 5: 4}[kind] or record[1:3] != b'\0\0':
                    raise ValueError()
                eof = kind == 1
            else:
                raise ValueError()
        except (ValueError, UnicodeError) as error:
            raise ValueError(f'Invalid Intel HEX record at line {number}') from error
    if not eof or not data_bytes:
        raise ValueError('HEX must contain data and a final EOF record')
    return hashlib.sha256(raw).hexdigest()


def run(namespace, _database, context, terminal):
    try:
        image = (context.workspace / namespace.image).resolve()
        digest = validate_hex(image)
        if not namespace.device.strip() or namespace.device.startswith('-'):
            raise ValueError('Specify an explicit LinkServer device name, e.g. MCXA156')
        executable = namespace.linkserver or shutil.which('LinkServer')
        if not executable:
            fallback = Path('/usr/local/LinkServer/LinkServer')
            if fallback.is_file():
                executable = str(fallback)
        if not executable:
            raise ValueError('LinkServer not found; use --linkserver /path/to/LinkServer')
        command = [executable, 'flash', '--update-mode', 'none']
        if namespace.probe:
            command += ['--probe', namespace.probe]
        command += [namespace.device, 'load', str(image)]
        print(f' + image: {image}')
        print(f' + SHA256: {digest}')
        print(' + Direct LinkServer flash: no West, build, or automatic mass erase.')
        print(' + HEX addresses determine what is written; project/signature compatibility is not checked.')
        print(' + command: ' + shlex.join(command), flush=True)
        if namespace.dry_run:
            return 0
        result = subprocess.run(command, cwd=context.workspace, check=False)
        if result.returncode:
            print(terminal.red(f'LinkServer failed ({result.returncode})'))
            return result.returncode if result.returncode > 0 else 1
        print(' + firmware flashed successfully')
        return 0
    except (OSError, ValueError) as error:
        print(terminal.red(f'Flash file failed: {error}'))
        return 2
    except KeyboardInterrupt:
        print(terminal.red('Flash interrupted; target programming may be incomplete.'))
        return 130
