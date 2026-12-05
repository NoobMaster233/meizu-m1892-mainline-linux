#!/usr/bin/env python3
"""Add Debian's unmounted preen check without changing kernel/DT/USB/UEFI."""
import argparse
import gzip
import importlib.util
import json
import os
from pathlib import Path
import re
import stat
import struct
import subprocess
import tempfile

from initramfs_filesystem import compress_for_kernel, merge_checker, read_newc, read_runtime, sha, write_newc


def load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('source', type=Path)
    p.add_argument('source_sha256')
    p.add_argument('fsck_runtime', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    scripts = Path(__file__).resolve().parent
    if not a.source.is_file() or a.source.stat().st_size != 67108864:
        raise SystemExit('Expected full accepted Boot')
    if not a.output.is_absolute() or a.output.exists() or not a.output.parent.is_dir():
        raise SystemExit('Expected new output directory under an existing parent')
    subprocess.run([str(scripts/'preflight.sh'), 'boot-derive'], check=True,
                   env=dict(os.environ, M1892_DEBIAN_BUILD_ROOT=str(a.output)))
    runtime, runtime_sha = read_runtime(a.fsck_runtime)
    tools = load(scripts/'derive-development-usb-boot.py', 'boot_tools')
    boot_tools = scripts.parent.parent/'m1892-boot/scripts'
    audit = load(boot_tools/'audit-nested-recovery.py', 'boot_audit')
    header = load(boot_tools/'inspect_boot_v0.py', 'boot_header')
    raw = a.source.read_bytes()
    if sha(raw) != a.source_sha256:
        raise SystemExit('Source Boot identity mismatch')
    info = tools.run('avbtool', 'info_image', '--image', a.source).decode()
    if not re.search(r'^Algorithm:\s+NONE$', info, re.M) or not re.search(r'Partition Name:\s+boot$', info, re.M):
        raise SystemExit('Expected unlocked Boot, never Recovery')
    salt = re.search(r'^\s+Salt:\s+([0-9a-f]{64})$', info, re.M).group(1)
    outer = audit.parse_boot(raw, 'source outer')
    inner = audit.parse_boot(outer['ramdisk'], 'source inner')
    if (outer['header_version'], outer['page_size'], inner['header_version'], inner['page_size']) != (1, 2048, 0, 4096):
        raise SystemExit('Unexpected nested Boot layout')
    if struct.unpack_from('<IQI', raw, 1632) != (0, 0, 1648) or outer['second_size'] or inner['second_size']:
        raise SystemExit('Unexpected additional payload')
    before = read_newc(audit.decompress_initramfs(inner['ramdisk']))
    if b'root_mode=persistent-userdata\n' not in before['init'][1]:
        raise SystemExit('Only persistent root handoffs are supported')
    files = merge_checker(before, runtime, scripts.parent/'initramfs/init-stage2.in')
    ramdisk = compress_for_kernel(write_newc(files), inner['kernel'])
    subprocess.run(['sh', '-n'], input=files['init'][1], check=True)
    with tempfile.TemporaryDirectory(prefix='m1892-fsck-boot-', dir=a.output.parent) as td:
        work = Path(td)
        payload = inner['kernel']
        dtbs = [m.start() for m in re.finditer(b'\xd0\x0d\xfe\xed', payload)
                if m.start()+8 <= len(payload) and
                m.start()+struct.unpack_from('>I', payload, m.start()+4)[0] == len(payload)]
        if len(dtbs) != 1:
            raise SystemExit('Ambiguous source device tree')
        (work/'source.dtb').write_bytes(payload[dtbs[0]:])
        if tools.run('fdtget', '-t', 's', work/'source.dtb', '/', 'model').strip() != b'Meizu 16th Plus (M1892)':
            raise SystemExit('Wrong source device model')
        nested = tools.pack_android(inner, inner['kernel'], ramdisk, inner['command_line'], 'inner', work, header)
        candidate = tools.pack_android(outer, outer['kernel'], nested.read_bytes(), outer['command_line'], 'outer', work, header)
        candidate = candidate.rename(work/'boot.img')
        tools.run('avbtool', 'add_hash_footer', '--image', candidate, '--partition_size', 67108864,
                  '--partition_name', 'boot', '--salt', salt)
        tools.run('avbtool', 'verify_image', '--image', candidate)
        result = candidate.read_bytes()
    new_outer = audit.parse_boot(result, 'candidate outer')
    new_inner = audit.parse_boot(new_outer['ramdisk'], 'candidate inner')
    # Do not expand the accepted firmware loading envelope when adding tools.
    # The rejected gzip candidate expanded it; XZ keeps this input smaller.
    if new_outer['payload_end'] > outer['payload_end'] or new_outer['ramdisk_size'] > outer['ramdisk_size']:
        raise SystemExit('Filesystem-check payload exceeds accepted loading envelope')
    for old, new in ((outer, new_outer), (inner, new_inner)):
        for key in ('kernel_addr', 'ramdisk_addr', 'second_size', 'second_addr', 'tags_addr', 'page_size', 'header_version', 'os_version', 'command_line', 'kernel'):
            if old[key] != new[key]:
                raise SystemExit('Unrelated boot component changed: '+key)
    if result[1632:1648] != raw[1632:1648] or len(result) != len(raw):
        raise SystemExit('Outer layout changed')
    independent_files = audit.parse_newc(audit.decompress_initramfs(new_inner['ramdisk']))
    if any(independent_files.get(name) != data for name, (mode, data) in files.items() if not stat.S_ISDIR(mode)):
        raise SystemExit('Independent initramfs contents differ')
    a.output.mkdir(mode=0o700)
    image = a.output/'m1892-filesystem-check-boot-local.img'
    image.write_bytes(result)
    metadata = dict(schema=1, source_boot_sha256=a.source_sha256, boot_sha256=sha(result),
                    fsck_runtime_sha256=runtime_sha, uefi_sha256=sha(outer['kernel']),
                    kernel_dtb_sha256=sha(inner['kernel']), initramfs_sha256=sha(ramdisk),
                    previous_initramfs_sha256=sha(inner['ramdisk']), init_sha256=sha(files['init'][1]),
                    usb_policy='unchanged', filesystem_check='unmounted-e2fsck-preen',
                    initramfs_compression='xz-crc32-verified-kernel',
                    payload_size=new_outer['payload_end'], accepted_loading_envelope=outer['payload_end'],
                    builder_sha256=sha(Path(__file__).read_bytes()), owner_local_only=True,
                    unsafe_result='hold-recovery', device_operation_performed=False,
                    runtime_verified=False, userdata_formatted=False, recovery_modified=False)
    encoded = (json.dumps(metadata, indent=2)+'\n').encode()
    (a.output/'BUILD-METADATA.json').write_bytes(encoded)
    (a.output/'SHA256SUMS').write_text(f'{sha(result)}  {image.name}\n{sha(encoded)}  BUILD-METADATA.json\n')
    print(json.dumps(metadata, indent=2))


if __name__ == '__main__':
    main()
