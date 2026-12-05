#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu
export PYTHONDONTWRITEBYTECODE=1
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
python3 "$root/tools/verify-source.py" "$root"
python3 "$root/tools/test-source-privacy.py"
python3 - "$root" <<'PY'
import ast, json, pathlib, re, shlex, subprocess, sys
root = pathlib.Path(sys.argv[1])
count = 0
for path in sorted((root / 'src/debian').rglob('*')):
    if not path.is_file():
        continue
    if path.suffix == '.py':
        ast.parse(path.read_text(), filename=str(path.relative_to(root)))
    first = path.read_bytes().split(b'\n', 1)[0]
    if first in (b'#!/bin/sh', b'#!/bin/bash', b'#!/usr/bin/env bash'):
        subprocess.run(['bash' if b'bash' in first else 'sh', '-n', str(path)], check=True)
        count += 1
for path in root.glob('*.md'):
    for target in re.findall(r'\]\(([^)]+)\)', path.read_text()):
        if '://' in target or target.startswith('#'):
            continue
        if not (path.parent / target.split('#', 1)[0]).exists():
            raise SystemExit(f'Broken documentation link: {path.name}: {target}')
print(f'SHELL_SYNTAX_AND_DOC_LINKS_PASS scripts={count}')
wifi = root / 'src/debian/userspace/vowifi'
service_example = json.loads((wifi / 'service.example.json').read_text())
carrier_example = json.loads((wifi / 'ims.example.json').read_text())
if service_example.get('slot') is not None or service_example.get('iccid'):
    raise SystemExit('The release must leave SIM selection to the device owner')
if carrier_example != [{'mcc': '', 'mnc': '', 'epdg': ''}]:
    raise SystemExit('The release must not provide a default carrier')
unit = (wifi / 'm1892-wifi-sms.service').read_text().splitlines()
commands = [shlex.split(line.split('=', 1)[1]) for line in unit if line.startswith('ExecStart=')]
if len(commands) != 1 or not {'-wifi-sms-inbox', '-receive-only', '-require-active-slot'}.issubset(commands[0]):
    raise SystemExit('Unexpected Wi-Fi SMS service options')
if any(arg.lstrip('-').split('=', 1)[0] in {'slot', 'epdg', 'imei'} or arg.startswith('-owner-') for arg in commands[0][1:]):
    raise SystemExit('The Wi-Fi SMS unit must not override the local SIM profile')
if not {'ConditionPathExists=/etc/m1892/wifi-sms/service.json',
        'ConditionPathExists=/etc/m1892/wifi-sms/ims.json'}.issubset(unit):
    raise SystemExit('Explicit local configuration is required')
print('WIFI_SMS_PROFILE_IS_OPT_IN_PASS')
PY
scripts=$root/src/debian/scripts
sh "$scripts/test-commission-stage7-geometry.sh"
bash "$scripts/test-oem-account-state-machine.sh"
sh "$scripts/test-initialstart-policy.sh"
python3 "$scripts/test-release-image-privacy.py"
for name in stage6-oem-image.env stage6-oem-development-image.env; do
    (
        M1892_DEBIAN_CONFIG_DIR=$root/src/debian/config
        export M1892_DEBIAN_CONFIG_DIR
        . "$M1892_DEBIAN_CONFIG_DIR/$name"
        test "$M1892_ACCOUNT_MODE" = oem-owner
        test "$M1892_STAGE3_SUSPEND_POLICY" = masked
    )
done
echo SOURCE_CONTRACT_PASS
