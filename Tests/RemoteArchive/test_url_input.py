"""Pasted-URL normalization, web-page detection and User-Agent with the real console.

Uses the loopback fixture server only. Proxy discovery is exercised implicitly
(every request goes through the automatic-proxy session); behavior behind a real
system proxy or PAC script is a manual acceptance step.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import threading
import zipfile

from test_remote import FixtureServer, ROOT

ARABIC = 'ملف'  # "file"
ARABIC_ESCAPED = '%D9%85%D9%84%D9%81'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, default=ROOT / '.build/native/7z.exe')
    args = parser.parse_args()
    exe = args.exe.resolve()
    runs = ROOT / '.build/native/runs'
    runs.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='url-input-', dir=runs))
    archive = work / 'sample.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('docs/target.txt', b'selected remote member\n' * 50)
    data = archive.read_bytes()
    spoofed = 'invoice‮gpj.zip'  # right-to-left override disguising the extension
    files = {'sample.zip': data, ARABIC + '.zip': data, 'my archive.zip': data, spoofed: data,
             'page.html': b'<!DOCTYPE html><html><body>Sharing page</body></html>'}
    cases = []

    def run(label, arguments, success=True, hint=None):
        result = subprocess.run([str(exe), *map(str, arguments), '-sccUTF-8', '-bd'],
                                cwd=work, capture_output=True, timeout=60)
        output = (result.stdout + result.stderr).decode('utf-8', errors='replace').replace('\r\n', '\n')
        (work / (label + '.txt')).write_text(output, encoding='utf-8')
        assert (result.returncode == 0) == success, (label, result.returncode, output)
        assert 'private-token' not in output, (label, 'URL secret leaked', output)
        if hint:
            assert hint in output, (label, hint, output)
        cases.append(dict(label=label, exit_code=result.returncode))
        print('PASS ' + label, flush=True)
        return output

    server = FixtureServer(files)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    base = f'http://127.0.0.1:{server.server_port}'

    def paths_since(start):
        return [r['path'] for r in server.records[start:]]

    try:
        # Non-ASCII path text is sent as UTF-8 percent escapes; the title is decoded.
        for label, url in (('unicode-raw', f'{base}/ok/{ARABIC}.zip'),
                           ('unicode-escaped', f'{base}/ok/{ARABIC_ESCAPED}.zip')):
            start = len(server.records)
            output = run(label, ['l', url, '-slt'])
            assert f'Path = {ARABIC}.zip' in output, output
            assert set(paths_since(start)) == {f'/ok/{ARABIC_ESCAPED}.zip'}, paths_since(start)
        start = len(server.records)
        target = work / 'unicode-extract'
        run('unicode-extract', ['x', f'{base}/ok/{ARABIC}.zip', 'docs/target.txt', '-o' + str(target), '-y'])
        assert (target / 'docs/target.txt').read_bytes() == b'selected remote member\n' * 50
        assert all(p.startswith(f'/ok/{ARABIC_ESCAPED}.zip') for p in paths_since(start))

        start = len(server.records)
        run('space-in-path', ['l', f'{base}/ok/my archive.zip'])
        assert set(paths_since(start)) == {'/ok/my%20archive.zip'}, paths_since(start)

        # Surrounding spaces, direction marks (common when copying from Arabic text)
        # and fragments are dropped; signed queries stay byte-exact.
        start = len(server.records)
        run('padding-and-fragment',
            ['l', f'\u200f  {base}/ok/sample.zip?sig=private-token%2Ftest&x=1&x=2#section \t\u200e'])
        assert set(paths_since(start)) == {'/ok/sample.zip?sig=private-token%2Ftest&x=1&x=2'}, paths_since(start)
        start = len(server.records)
        run('unicode-query', ['l', f'{base}/ok/sample.zip?name={ARABIC}&sig=private-token'])
        assert set(paths_since(start)) == {f'/ok/sample.zip?name={ARABIC_ESCAPED}&sig=private-token'}

        # Bidirectional controls are never shown in the title.
        output = run('bidi-override-title', ['l', f'{base}/ok/{spoofed}', '-slt'])
        assert 'Path = invoice_gpj.zip' in output, output
        assert '‮' not in output

        # Control characters still cannot form a URL; nothing is requested.
        start = len(server.records)
        run('control-character', ['l', f'{base}/ok/sample\x01.zip'], False,
            'characters that cannot be used')
        assert len(server.records) == start

        # An internationalized host is converted to Punycode before name resolution.
        run('idn-host', ['l', 'http://éxample.invalid/sample.zip'], False,
            'Cannot resolve the server name')

        # Sharing links that return a web page get an actionable explanation.
        hint = 'This link opens a web page, not the archive file.'
        for command in ('l', 't'):
            run('html-page-' + command, [command, f'{base}/html-page/sample.zip?sig=private-token'], False, hint)
            run('html-range-' + command, [command, f'{base}/html-range/page.html'], False, hint)
        # An archive mislabeled as text/html is still accepted.
        run('html-mislabeled-archive', ['t', f'{base}/html-range/sample.zip'])

        agents = {r['user_agent'] for r in server.records}
        assert len(agents) == 1 and next(iter(agents)).startswith('7-Zip-Remote/'), agents
    finally:
        server.shutdown()
        server.server_close()
        report = dict(executable=str(exe), executable_sha256=hashlib.sha256(exe.read_bytes()).hexdigest(),
                      cases=cases, requests=server.records)
        (work / 'report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
        print('Report: ' + str(work / 'report.json'), flush=True)
    print(f'All {len(cases)} URL input scenarios passed.')


if __name__ == '__main__':
    main()
