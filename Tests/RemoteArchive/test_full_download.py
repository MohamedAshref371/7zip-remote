"""Opt-in full download for servers without byte-range support (roadmap 1.3).

Downloading the entire archive defeats remote browsing, so it never happens
without explicit consent: the console needs -shttp-full-download and the File
Manager Agent needs its per-open flag (set only after the user confirms the
warning). Uses the loopback fixture server only.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import threading
import time
import zipfile

from test_remote import FixtureServer, ROOT

SWITCH = '-shttp-full-download'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, default=ROOT / '.build/native/7z.exe')
    parser.add_argument('--agent', type=Path, help='agentcheck.exe for the File Manager Agent checks')
    args = parser.parse_args()
    exe = args.exe.resolve()
    runs = ROOT / '.build/native/runs'
    runs.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='full-download-', dir=runs))
    target = b'full download member\n' * 200
    archive = work / 'sample.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('000-data.bin', os.urandom(1 << 20))
        z.writestr('docs/target.txt', target)
    data = archive.read_bytes()
    # A private TEMP folder shows that every temporary copy is deleted.
    temp = work / 'temp'
    temp.mkdir()
    env = dict(os.environ, TEMP=str(temp), TMP=str(temp))
    cases = []

    server = FixtureServer({'sample.zip': data,
                            'page.html': b'<!DOCTYPE html><html><body>Sharing page</body></html>'})
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f'http://127.0.0.1:{server.server_port}'

    def leftovers():
        return sorted(p.name for p in temp.iterdir())

    def run(label, arguments, success=True, hints=(), absent=()):
        start = len(server.records)
        began = time.monotonic()
        result = subprocess.run([str(exe), *map(str, arguments), '-sccUTF-8', '-bd'],
                                cwd=work, capture_output=True, timeout=60, env=env)
        output = (result.stdout + result.stderr).decode('utf-8', errors='replace').replace('\r\n', '\n')
        (work / (label + '.txt')).write_text(output, encoding='utf-8')
        assert (result.returncode == 0) == success, (label, result.returncode, output)
        assert 'private-token' not in output, (label, 'URL secret leaked', output)
        for hint in hints:
            assert hint in output, (label, hint, output)
        for text in absent:
            assert text not in output, (label, text, output)
        assert not leftovers(), (label, 'temporary file left behind', leftovers())
        records = server.records[start:]
        cases.append(dict(label=label, exit_code=result.returncode, requests=len(records),
                          seconds=round(time.monotonic() - began, 3)))
        print('PASS ' + label, flush=True)
        return output, records

    no_ranges = 'The server does not support partial downloads for this URL.'
    try:
        # Without consent the open fails as before, after the single probe, and
        # the console names the switch that allows a full download.
        for command in ('l', 't'):
            _, records = run('declined-' + command, [command, f'{base}/full/sample.zip?sig=private-token'],
                             False, (no_ranges, SWITCH))
            assert len(records) == 1 and (records[0]['start'], records[0]['end']) == (0, 0), records
        # Servers that support ranges never mention the switch.
        run('ranges-error-without-hint', ['t', f'{base}/missing-etag/sample.zip'], False, (), (SWITCH,))

        # With consent the archive is downloaded once, from the probe response.
        output, records = run('list', ['l', f'{base}/full/sample.zip?sig=private-token', SWITCH],
                              True, ('docs\\target.txt', 'the entire archive will be downloaded'))
        assert len(records) == 1, records
        for command in ('x', 'e'):
            out = work / ('extract-' + command)
            _, records = run('extract-' + command, [command, f'{base}/full/sample.zip', 'docs/target.txt',
                                                    SWITCH, '-o' + str(out), '-y'])
            assert len(records) == 1, records
            path = out / ('docs/target.txt' if command == 'x' else 'target.txt')
            assert path.read_bytes() == target
        run('test', ['t', f'{base}/full/sample.zip', SWITCH])
        # Unknown length (closed connection) and chunked transfer coding.
        run('unknown-length', ['t', f'{base}/full-unknown/sample.zip', SWITCH])
        run('chunked', ['t', f'{base}/full-chunked/sample.zip', SWITCH])

        # A server that supports ranges still uses them; nothing is downloaded in full.
        _, records = run('ranges-preferred', ['x', f'{base}/ok/sample.zip', 'docs/target.txt', SWITCH,
                                              '-o' + str(work / 'ranges'), '-y'])
        assert len(records) > 1 and sum(r['end'] - r['start'] + 1 for r in records) < len(data), records

        # Validation stays strict for full downloads.
        run('declared-length-not-met', ['t', f'{base}/ignore/sample.zip', SWITCH], False,
            ('The full download was interrupted.',))
        run('encoded', ['t', f'{base}/full-encoded/sample.zip', SWITCH], False,
            ('Compressed (encoded) HTTP responses are not supported.',))
        run('web-page', ['t', f'{base}/html-page/page.html', SWITCH], False,
            ('This link opens a web page, not the archive file.',))
        # A stalled body fails after the receive timeout instead of hanging.
        run('stalled-body', ['t', f'{base}/full-stall/sample.zip', SWITCH], False,
                   ('The full download was interrupted.',))
        assert cases[-1]['seconds'] < 30, cases[-1]
        server.release_holds.set()

        # The switch is only valid for remote read-only commands.
        run('switch-local-rejected', ['l', archive, SWITCH], False, ('-shttp-full-download requires',))
        run('switch-add-rejected', ['a', f'{base}/full/sample.zip', 'x.txt', SWITCH], False)

        if args.agent:
            agent = args.agent.resolve()

            def agent_run(label, url, extra=(), expected=0, hints=()):
                result = subprocess.run([str(agent), url, str(work / label), *extra],
                                        capture_output=True, timeout=60, env=env)
                text = (result.stdout + result.stderr).decode('utf-8', errors='replace')
                (work / (label + '.log')).write_text(text, encoding='utf-8')
                assert result.returncode == expected, (label, result.returncode, text)
                assert 'private-token' not in text
                for hint in hints:
                    assert hint in text, (label, hint, text)
                assert not leftovers(), (label, 'temporary file left behind', leftovers())
                cases.append(dict(label='agent-' + label, exit_code=result.returncode))
                print('PASS agent-' + label, flush=True)
                return text

            # Without the consent flag the Agent reports why, with the size for the warning.
            start = len(server.records)
            text = agent_run('declined', f'{base}/full/sample.zip?sig=private-token', expected=1,
                             hints=(no_ranges, f'RANGES_UNSUPPORTED {len(data)} 1'))
            assert len(server.records) - start == 1
            text = agent_run('declined-unknown', f'{base}/full-unknown/sample.zip', expected=1,
                             hints=('RANGES_UNSUPPORTED 0 0',))
            text = agent_run('declined-ranges', f'{base}/missing-etag/sample.zip', expected=1)
            assert 'RANGES_UNSUPPORTED' not in text
            # With consent: one request, browsing and extraction from the local copy.
            # The persistent cache is not used (it cannot be revalidated without ranges).
            cache = work / 'agent-cache'
            start = len(server.records)
            text = agent_run('accepted', f'{base}/full/sample.zip', ['--full-http-download',
                             '--cache-dir=' + str(cache)],
                             hints=('FULL_DOWNLOAD 1', 'Entire archive downloaded to a temporary file'))
            assert len(server.records) - start == 1
            assert (work / 'accepted/target.txt').read_bytes() == target
            stats = re.findall(r'NETWORK (open|extract|test) (\d+) (\d+) (\d+)', text)
            assert stats[0][1:] == (str(len(data)), str(len(data)), '1'), stats
            assert all(s[1] == '0' and s[3] == '0' for s in stats[1:]), stats
            assert not any(p.is_file() for p in cache.rglob('*')), list(cache.rglob('*'))
            # The flag changes nothing for servers that support ranges.
            agent_run('accepted-ranges', f'{base}/ok/sample.zip', ['--full-http-download'],
                      hints=('FULL_DOWNLOAD 0',))
            # Cancelling a full download stops it promptly and removes the copy.
            began = time.monotonic()
            server.release_holds.clear()
            agent_run('cancel', f'{base}/full-stall/sample.zip', ['--full-http-download',
                      '--cancel-open-ms=500'], expected=3)
            assert time.monotonic() - began < 10
            server.release_holds.set()
    finally:
        server.release_holds.set()
        server.shutdown()
        server.server_close()
        report = dict(executable=str(exe), executable_sha256=hashlib.sha256(exe.read_bytes()).hexdigest(),
                      cases=cases, requests=server.records)
        (work / 'report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
        print('Report: ' + str(work / 'report.json'), flush=True)
    print(f'All {len(cases)} full-download scenarios passed.')


if __name__ == '__main__':
    main()
