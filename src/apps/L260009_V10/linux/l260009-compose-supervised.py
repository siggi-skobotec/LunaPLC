#!/usr/bin/python3
# SPDX-License-Identifier: Apache-2.0
"""Offline, serialized lifecycle for the merged L260009 Torizon image.

Only stale network attachments are repaired. Named volumes are never removed.
This does not replace the MCU supervisor or feed the hardware watchdog.
"""
import fcntl
import json
from pathlib import Path
import subprocess
import sys
import time

COMPOSE = ['/usr/bin/docker-compose', '-p', 'torizon', '-f',
           '/var/sota/storage/docker-compose/docker-compose.yml', '-f',
           str(Path(__file__).resolve().with_name('compose-runtime.yml'))]


def run(args, timeout=60):
    result = subprocess.run(args, capture_output=True, text=True, timeout=timeout)
    if result.returncode:
        # Do not print resolved Compose configuration (contains credentials).
        raise RuntimeError(f'{args[0]} failed ({result.returncode}): {result.stderr[-1500:]}')
    return result.stdout


def stale_services(containers, network_ids, expected):
    stale = set()
    for container in containers:
        labels = container['Config'].get('Labels') or {}
        if labels.get('com.docker.compose.project') != 'torizon':
            continue
        service = labels.get('com.docker.compose.service')
        if service not in expected:
            continue
        for name, attachment in container['NetworkSettings']['Networks'].items():
            old = attachment.get('NetworkID')
            if name in expected[service] and old and old != network_ids.get(name):
                stale.add(service)
    return sorted(stale)


def ready_services(containers):
    return {c['Config']['Labels'].get('com.docker.compose.service') for c in containers
            if c['State'].get('Running') and
            c['State'].get('Health', {}).get('Status', 'healthy') == 'healthy'}


def start():
    config = json.loads(run(COMPOSE + ['config', '--format', 'json']))
    networks = config.get('networks', {})
    expected = {service: {networks[n]['name'] for n in settings.get('networks', {})}
                for service, settings in config['services'].items()}
    ids = run(['/usr/bin/docker', 'network', 'ls', '-q']).split()
    network_ids = {n['Name']: n['Id'] for n in
                   (json.loads(run(['/usr/bin/docker', 'network', 'inspect'] + ids)) if ids else [])}
    ids = run(['/usr/bin/docker', 'ps', '-aq', '--filter',
               'label=com.docker.compose.project=torizon']).split()
    containers = json.loads(run(['/usr/bin/docker', 'inspect'] + ids)) if ids else []
    stale = stale_services(containers, network_ids, expected)
    if stale:
        print('Repairing stale network attachments: ' + ', '.join(stale), flush=True)
        run(COMPOSE + ['up', '-d', '--no-deps', '--force-recreate',
                       '--no-build', '--pull', 'never'] + stale, timeout=100)
    run(COMPOSE + ['up', '-d', '--remove-orphans', '--no-build', '--pull', 'never'], timeout=100)
    # Compose 2.26 --wait rejects this bridge's explicitly disabled inherited
    # healthcheck. Inspect effective runtime health instead: running is enough
    # only for containers without a healthcheck; web/NTP must be healthy.
    deadline = time.monotonic() + 60
    while True:
        ids = run(['/usr/bin/docker', 'ps', '-aq', '--filter',
                   'label=com.docker.compose.project=torizon'], timeout=5).split()
        current = json.loads(run(['/usr/bin/docker', 'inspect'] + ids, timeout=5)) if ids else []
        if set(config['services']) <= ready_services(current):
            break
        if time.monotonic() >= deadline:
            raise RuntimeError('containers did not become ready within 60 seconds')
        time.sleep(2)
    print('L260009 Compose startup completed', flush=True)


def main():
    if len(sys.argv) != 2 or sys.argv[1] not in ('start', 'stop'):
        raise RuntimeError('usage: l260009-compose-supervised.py start|stop')
    # Nonblocking: another lifecycle owner is an error, never parallel repair.
    with open('/run/lock/l260009-compose.lock', 'a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if sys.argv[1] == 'stop':
            # Compose stops dependency layers sequentially; four services can
            # each consume their 20-second grace. Do not race a still-running
            # daemon stop operation with the subsequent startup.
            run(COMPOSE + ['stop', '--timeout', '20'], timeout=110)
        else:
            start()


if __name__ == '__main__':
    try:
        main()
    except (RuntimeError, OSError, ValueError, KeyError, subprocess.TimeoutExpired) as error:
        print(f'L260009 Compose: {error}', file=sys.stderr, flush=True)
        sys.exit(1)
