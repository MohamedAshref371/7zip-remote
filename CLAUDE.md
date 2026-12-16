# CLAUDE.md

Guidance for Claude sessions working on this repository.

## Project

7-Zip Remote Archive Support: a fork of **7-Zip 26.05** (Windows x64) that opens
archives from direct HTTP(S) URLs with byte-range requests, browses them and
extracts selected files without downloading the whole archive. The upstream
engine and format handlers are reused; the extension lives mainly in:

- `CPP/Windows/HttpRangeSource.*` — WinHTTP range transport, proxy, URL
  normalization, redirects, retries, diagnostics.
- `CPP/Windows/HttpDiskCache.h` — optional persistent cache.
- `CPP/7zip/Common/HttpInStream.*` — `IInStream` over the transport.
- `CPP/7zip/UI/Common/Remote*.h` — shared UI helpers (`RemoteArchiveSource.h`).
- `CPP/7zip/UI/FileManager/` — Open URL, cache settings and renewal dialogs
  (`PanelItemOpen.cpp`, `RemoteCacheDialog.h`, `RemoteLang*.{h,inc}`).
- `CPP/7zip/UI/Console/`, `CPP/7zip/UI/Agent/` — console and Agent integration.
- `Tests/RemoteArchive/` — build scripts, loopback fixture server, test suites.
- `Notes/` — design notes; `Notes/30-roadmap.md` is the current plan.

## Working agreement with the maintainer

- **Language:** talk to the maintainer in **Arabic**. Everything committed to
  the repository — code, comments, commit messages, Notes, README, test names —
  is in **English**. Arabic appears in the repository only as translations in
  `Lang/ar.txt` and as test data.
- **Branching:** commit and push **directly to `main`** (the maintainer approved
  this). Keep one feature or fix per commit so any change can be reverted alone.
- **CI:** every push to `main` that touches non-Markdown files runs
  `.github/workflows/release-candidate.yml` (Windows, MSVC, full release gate).
  After pushing, find the run with
  `gh api "repos/MohamedAshref371/7zip-remote/actions/runs?head_sha=<sha>"`,
  wait for it, read the job log on failure, fix and push again. Report the
  final CI result to the maintainer; never call work done while CI is red.
- **Roadmap:** take the next item from `Notes/30-roadmap.md` unless the
  maintainer names one. Update its status table and the "Notes on completed
  items" section in the same change. Items marked as needing a maintainer
  decision (for example code signing) wait for that decision.
- **README:** keep the feature list and "Server Requirements and Limits" in
  sync with behavior changes.

## Engineering rules

- Keep upstream 7-Zip files minimally changed; put new logic in the remote
  files above and guard integration with `#ifdef Z7_HTTP`.
- Error messages and logs must never contain URLs, query strings or tokens.
  Transport errors are fixed English strings set through `Fail(...)`.
- Remote sessions are read-only. Keep ETag, range, length and size validation;
  weakening a check requires an explicit user opt-in.
- Redirect targets stay strictly validated; only user input is normalized
  (`NormalizeHttpUrlInput`). A valid ASCII URL must normalize to itself so
  cache identities do not change.
- **Localization:** every new user-visible string in the File Manager, including
  transport messages shown there, gets the next free ID (append only, never
  renumber) in `CPP/7zip/UI/FileManager/RemoteLangStrings.inc`, the same English
  text in `Lang/en.ttt` and an Arabic translation in `Lang/ar.txt` (both files
  use CRLF). `python Tests/RemoteArchive/test_localization.py` checks this.
- **MSVC is stricter than Zig/Clang:** the MSVC build uses `-Wall -WX` and an
  older Windows API level. Avoid constants and functions newer than the target
  (for example `WC_ERR_INVALID_CHARS`); resolve optional APIs at run time with
  `Z7_GET_PROC_ADDRESS`. A successful Zig build does not prove the MSVC build.
- Every behavior change gets loopback tests in `Tests/RemoteArchive/` (the
  fixture server is `FixtureServer` in `test_remote.py`), and new suites are
  added to `release_gate.py`.
- The extension version is `REMOTE_ARCHIVE_VERSION` in `CPP/7zip/RemoteVersion.h`.

## Building and testing

On Windows (authoritative, what CI runs):

```powershell
python -m pip install --target .build/tools ziglang==0.13.0
python Tests/RemoteArchive/release_gate.py --build
```

In a Linux cloud session (compile checks only; Wine does not run here):

```bash
python3 -m pip install --target .build/tools ziglang==0.13.0
python3 Tests/RemoteArchive/build.py --zig .build/tools/ziglang/zig            # transport, -Werror
python3 Tests/RemoteArchive/build.py --zig .build/tools/ziglang/zig --cache-check
python3 Tests/RemoteArchive/build_native.py --zig .build/tools/ziglang/zig --http --jobs 8   # 7z.dll + 7z.exe
python3 Tests/RemoteArchive/test_localization.py
```

File Manager sources are not covered by `build_native.py`. To compile-check one,
call `zig c++ -target x86_64-windows-gnu -std=c++17 -c -o <tmp>.o` with
`-DUNICODE -D_UNICODE -DZ7_HTTP -DZ7_LANG -DZ7_EXTERNAL_CODECS -DZ7_DEVICE_FILE`,
using absolute source paths and `ZIG_GLOBAL_CACHE_DIR`/`ZIG_LOCAL_CACHE_DIR`
under `.build/`. Some Windows headers are included with mixed case
(`CommCtrl.h`, `TlHelp32.h`); add an include directory of lowercase symlinks.

Build output stays under `.build/` (ignored by Git).

## Known issues

- `test_retry.py` asserts at least 0.23 s between retry attempts and can fail
  on a slow CI machine although the retry logic is correct. If only that
  timing assertion fails, re-run the failed job
  (`gh api -X POST repos/MohamedAshref371/7zip-remote/actions/runs/<id>/rerun-failed-jobs`)
  before investigating; making the bound tolerant is a pending cleanup.
- Proxy behavior behind a real system proxy or PAC script cannot be tested on
  loopback; it is a manual acceptance item in the roadmap.
