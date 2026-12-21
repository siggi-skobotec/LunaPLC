"""Export an existing native-signed application; never sign with a new key."""
# SPDX-License-Identifier: Apache-2.0
from pathlib import Path

from ..firmware_image import inspect_image
from ..firmware_bundle import inspect_bundle, FirmwareBundle, MAX_BUNDLE_BYTES

DEFAULT_PUBLIC_KEY = Path(
    'src/apps/L260007_V40/MCXA156_0/C0_M33F/keys/'
    'l260007_v40-dev-rsa-2048-public.pem'
)


def export_image(source: Path, public_key: Path, destination: Path):
    """Verify before creating output; bounded input, no overwrite or device I/O."""
    with source.open('rb') as stream:
        data = stream.read(MAX_BUNDLE_BYTES + 1)
    bundle = data.startswith(b'PK')
    image = (inspect_bundle if bundle else inspect_image)(data, public_key.read_bytes())
    extension = '.lunafw' if bundle else '.bin'
    if destination.suffix.lower() != extension:
        raise ValueError(f'Output must be a {extension} file')
    # Exclusive creation also refuses existing symlinks and the input path.
    with destination.open('xb') as stream:
        stream.write(data)
    return image


def run(namespace, _database, context, terminal):
    key = (context.workspace / namespace.public_key if namespace.public_key
           else context.repository / DEFAULT_PUBLIC_KEY)
    try:
        destination = context.workspace / namespace.output
        image = export_image(context.workspace / namespace.image, key, destination)
    except (OSError, ValueError) as error:
        print(terminal.red(f'Update export failed: {error}'))
        return 2
    print(f' + verified signed application: {destination}')
    if isinstance(image, FirmwareBundle):
        print(f' + jointly signed components: {len(image.images)}; cohort: {image.cohort}')
        print(' + Select this LUNAFW package in System > Firmware update.')
        return 0
    print(f' + project: {image.metadata["project_name"]}')
    print(f' + version: {".".join(map(str, image.version[:3]))}+{image.version[3]}')
    print(f' + SHA256: {image.sha256}')
    print(' + Select this BIN in System > Firmware update. Device compatibility is checked there.')
    return 0
