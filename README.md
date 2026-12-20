# 7-Zip Remote Archive Support

A Windows x64 release candidate based on **7-Zip 26.05** that can open archives from
direct HTTP/HTTPS URLs, browse their contents, and extract selected files using
HTTP byte-range requests.

The original 7-Zip engine and format handlers are reused. Depending on the archive
and its compression layout, selected extraction can avoid downloading the entire
archive.

**Status:** v1.0.0-rc2 is a Windows x64 release candidate. See
[GitHub Releases](https://github.com/MohamedAshref371/7zip-remote/releases)
for published downloads. The stable v1.0.0 release awaits real-server and
clean-machine acceptance. See the [rc2 candidate notes](Notes/29-release-candidate-rc2.md),
[rc1 notes](Notes/27-release-candidate.md),
[development validation](Notes/26-development-validation.md),
[implementation notes](Notes/README.md) and the [roadmap](Notes/30-roadmap.md).

## Features

- **File Manager:** File → Open URL..., archive browsing, selected extraction,
  password handling, and fresh-session Refresh.
- **Opening progress for TAR/RAR/RAR5/ISO:** the progress dialog shows the last
  filename discovered while scanning headers and the number of discovered
  items. Updates reuse the existing scan and cause no extra HTTP requests.
  Names become available after their headers are read (and decrypted, if needed).
  ISO reports full directory paths with Joliet/Rock Ridge naming and counts
  consecutive extents of the same file once.
- **Download block size:** Open URL offers 32, 64, 128, and 256 KiB blocks. The
  default remains 256 KiB. Smaller blocks can avoid downloading as much unused
  data while scanning sparse RAR headers, but can increase request counts when
  reading file data. The choice is remembered for Refresh and URL renewal;
  disk caches for different block sizes are kept separate.
- **Download only requested data:** optional Open URL checkbox disables block
  prefetch. Small reads request only the bytes asked for by the
  archive engine; larger reads may be split. Optional disk caching saves these
  exact parts and reuses them on subsequent opens, without padding or fetching
  extra bytes to complete a block. Many requests can make RAR/TAR header scans
  substantially slower; leave the default block mode on when speed matters. Archive
  metadata, engine buffering and solid-compression dependencies still require
  data beyond the selected file. The choice is remembered and retained on
  Refresh and URL renewal; unchecked uses the selected block size.
  Each block size and exact mode uses a separate cache generation. Cache reuse
  keeps the existing ETag/explicit-consent rules and integrity checks.
- **Renew expired links:** File → Renew archive URL... opens a replacement link,
  retaining the current folder and selection where possible. Linking previous
  cached parts requires separate consent to partial verification. Failed renewal
  preserves the previous view; interrupted extraction is restarted manually.
- **Archive type selection:** Auto, ZIP, 7z, RAR, ISO, or TAR. The single RAR choice detects
  the appropriate RAR/RAR5 handler internally. Refresh retains the selected type.
- **Console:** direct URLs for `l`, `x`, `e`, and `t`.
- **HTTP input stream:** WinHTTP transport, seekable reads, a bounded memory
  cache, and validation of ranges, lengths, and source size.
- **Redirects:** follow HTTP 301/302/303/307/308, including relative links, with
  at most five hops during the initial probe. Once the source is established, a redirect to another URL requires reopening with the final direct URL. HTTPS-to-HTTP redirects are rejected.
- **Automatic retries:** up to two retries for temporary network failures and
  HTTP 408/429/500/502/503/504. Waits are cancellable, respect `Retry-After`,
  and share the original range-request deadline.
- **Network diagnostics:** actionable messages for denied or expired links,
  authentication requirements, rate limits, server failures, unsupported partial
  downloads, and connection errors. Messages exclude URLs and access tokens.
- **System proxy:** uses the Windows proxy configuration, including PAC scripts
  and automatic detection, on Windows 8.1 and later; older systems use the
  user's static proxy. Loopback addresses connect directly. Proxy authentication
  is not supported yet.
- **Pasted links:** surrounding spaces, invisible direction marks and `#fragments`
  are removed; non-ASCII path and query text is sent as UTF-8 percent escapes,
  and internationalized host names are converted to Punycode. Already encoded
  and signed URLs are sent unchanged. The panel title shows the decoded file name.
- **Full download only with consent:** when a server ignores byte ranges, the
  File Manager warns that the entire archive (with its size, when known) must be
  downloaded and continues only if the user confirms; Cancel is the default and
  the answer is not remembered. The console needs `-shttp-full-download`. The copy
  is a temporary file deleted when the archive is closed; it is downloaded from a
  single request, can be cancelled, and is not stored in the persistent cache.
- **Sharing pages:** when a link returns an HTML page instead of the archive, the
  error explains how to copy the direct download link from the browser.
- **File Manager network progress:** downloaded body bytes, an approximate total
  download for selected ZIP/7z/RAR/RAR5/ISO extraction/testing, average transfer speed, and
  HTTP request count. Archive size is shown separately as a reference.
  Estimates account for cached blocks; solid 7z uses the full compressed block
  conservatively; RAR follows solid predecessors and ISO uses individual extents.
  Other formats, unsupported layouts, and archive opening show an unavailable estimate.
- **Selection preview:** the remote panel status bar shows **Unpacked** size and
  approximate additional **Download** before extraction, accounting for cached
  data. Solid archives are marked; hover for exact byte counts and an explanation.
  Unsupported layouts and very large selections show **unavailable**. Selecting
  files does not initiate HTTP requests. See [selection preview notes](Notes/20-selection-preview.md).
- **Optional disk cache:** Open URL → **Cache settings...** enables persistent
  archive parts in a chosen folder, with an optional space limit and safe Clear.
  Exact resource/strong-ETag matches can reuse parts automatically. v1.0.0-rc1
  stores GUI preferences under `Software\7-Zip Remote`, separately from upstream
  7-Zip; existing v0.5.0 choices are not imported. Changed URLs
  and ETag bypass need separate consent to partial verification before reusing
  old data. See [cache settings and verification](Notes/21-persistent-cache.md).
- **Compact exact-read cache:** saves the downloaded ranges in one data file,
  with checksums and an in-memory index, reducing the number of tiny part files.
  Earlier cache entries remain readable. Cache quotas may evict a whole data
  file when necessary; a missing part is downloaded again when needed.
- **Clear opening stages:** connecting, checking saved parts and reading headers;
  discovered items are labeled separately from the current extraction item.
  Unknown item totals show counts and elapsed time without a fabricated percent.
- **ETag policy:** the Open URL dialog initially leaves **Skip ETag verification**
  unchecked and remembers the user's choice. The console verifies ETags by
  default and exposes `-shttp-no-etag` to opt out.
- **Read-only remote sessions:** archive update, deletion, renaming, and editor
  writeback are blocked. Extraction uses the existing output and zone policies.

When ETag verification is skipped, file changes that preserve the total size can
go undetected. Range, length, size, TLS, and the archive handlers' integrity checks
remain active. Enable verification when the server provides a strong ETag.

## Build

Requirements:

- Windows with **Visual Studio Desktop development with C++**, the MSVC x64/x86
  tools, and a Windows SDK.
- Python 3.

From the repository root:

```powershell
python Tests/RemoteArchive/build_msvc.py --http --rebuild --agent-check --bin-dir .build/msvc/release-candidate
```

The script discovers Visual Studio, loads its x64 environment, and builds the
engine, console, and File Manager through the upstream `nmake` files, including
MASM assembly. A separate GNU make installation is unnecessary for this route.
`--agent-check` also builds the headless integration harness.

The output directory contains `7z.dll`, `7z.exe`, `7zFM.exe`, and
`agentcheck.exe`. Keep the DLL and the copied `Lang/` folder beside the executables.
Choose **Tools → Options → Language** to change the interface language. The
original translations are included; remote additions currently include Arabic
and fall back to English in other languages. Remote Open URL, cache settings,
and URL renewal dialogs mirror their layout when Arabic is selected. See
[localization notes](Notes/28-localization.md). Build artifacts and logs
stay under `.build/`; the installed copy of 7-Zip is unchanged.

Without `--http`, the build uses the ordinary local-file behavior. Portable
Zig/Clang build instructions are available in the [test and build guide](Tests/RemoteArchive/README.md).

## Use

### File Manager

```powershell
& .\.build\msvc\release-candidate\7zFM.exe
```

For the portable ZIP, close an older File Manager instance and launch
`7zRemoteFM.exe` from the extracted versioned folder. **Help →
About 7-Zip Remote** should show the version printed on that folder;
`26.05` is the underlying 7-Zip engine version.

1. Choose **File → Open URL...** and paste a direct archive URL.
2. Leave **Archive type** on **Auto**, or choose ZIP, 7z, RAR, ISO, or TAR if known.
3. Select the desired ETag policy; bypass is initially unchecked. Both the ETag
   bypass and unverified cache reuse choices are remembered after pressing OK.
4. Browse and extract items through the normal File Manager controls.

**View → Refresh** opens a fresh source and retains the type and ETag choices.
The current subfolder is restored when possible; refreshing inside a nested
archive returns to the outer remote archive. A failed refresh preserves the
previous view. Refresh temporarily hands off the disk-cache lock so the new
session can reuse saved parts immediately, subject to the same verification policy. URLs are kept in the session; displayed/history paths use a
sanitized archive name.

The portable build keeps its File Manager preferences separate from installed
7-Zip. If you explicitly change associations under **Tools → Options → System**,
those choices still change Windows file associations.

### Renew a download link

With a remote archive open, choose **File → Renew archive URL...** and paste a
new direct URL. The command also becomes an offered action after HTTP 403/404/410
errors during extraction/testing, or after a failed Refresh. Prompts wait until
the current operation and its error dialogs finish.

For a changed URL, choose whether to link the previous cache: **Yes** runs fresh
metadata/sample checks before reusing parts; **No** opens without linking that
cache; **Cancel** leaves the current session alone. Samples cannot prove full
content equality, even when both servers return the same ETag. The existing
ETag verification setting remains in effect. No URL history is saved.

The previous folder, flat view and selected names are restored when available.
Renewing from a nested archive returns to the outer archive. If renewal fails,
the previous view survives; an expired old link may still prevent further reads.
Run Extract/Test again after successful renewal. Existing overwrite prompts
still apply; decompression does not resume from the point where it stopped.

### Disk cache

Open **Cache settings...** to enable it and choose storage. Leave ETag verification
on for automatic verified reuse. To link a changed URL, select a saved archive
and explicitly confirm **Reuse old cache without full version verification**.
That independent choice is also required for old data when skipping ETag; samples
can miss changes outside the checked regions. Clear skips active archives, so
close them and clear again if needed. Busy or failed cache I/O uses memory.
Cache settings are retained on Refresh and apply to new GUI opens; the console
continues to use its existing memory cache defaults.

### Console

```powershell
$sevenzip = '.\.build\msvc\release-candidate\7z.exe'

& $sevenzip l 'https://example.com/archive.zip'
& $sevenzip x 'https://example.com/archive.zip' 'docs/readme.txt' -oOut
& $sevenzip t 'https://example.com/archive.7z' 'docs/readme.txt'

# For servers without a strong ETag:
& $sevenzip l 'https://example.com/archive.zip' -shttp-no-etag

# For servers without byte-range support (downloads the entire archive):
& $sevenzip x 'https://example.com/archive.zip' -shttp-full-download
```

These URLs are placeholders. The unified RAR selection described above belongs
to the remote File Manager interface; standard console format switches retain
their existing behavior.

## Server Requirements and Limits

- URLs must point directly to archive data. Correct single-range **HTTP 206**
  responses and a known total size are required. Strict mode additionally needs
  a strong ETag on every response.
- Remote archives are read-only and currently single-volume.
- Browser login/cookies, sharing-page resolution and proxy authentication are
  not implemented.
- Servers without byte-range support (a full **HTTP 200** response) can be opened
  only by downloading the entire archive, after explicit consent (File Manager
  warning; console `-shttp-full-download`). The download must not be
  content-encoded and must match its `Content-Length` when one is sent; without a
  length, an early closed connection cannot be detected and only the archive
  handlers' integrity checks apply. An interrupted full download is not resumed
  or retried automatically. The temporary copy uses the Windows TEMP folder and
  needs free space for the whole archive.
- Failed partial ranges restart from their beginning; retry bytes count toward
  actual downloads. Source identity, range and size checks remain active.
  ETag bypass retains its existing same-size-change limitation.
- Redirect destinations must satisfy the same HTTP(S), range and version checks.
  Cookies and authentication remain disabled. Signed query strings are preserved
  as supplied by each Location; old query parameters are not appended to new URLs.
- Solid compression may require reading and decompressing preceding data,
  potentially most or all of the archive. Savings depend on the archive layout.
- HTTP requests can be cancelled while response headers or body data are pending,
  with cancellation checks during asynchronous waits. Separate network statistics are shown in File Manager progress
  dialogs; the console does not yet display these statistics.
- Remote compatibility has coverage for ZIP, 7z, and single-volume RAR/RAR5
  samples. Other handlers and advanced format features need separate validation.

## Tests and Validation

The release gate runs the Windows x64 build and the automated network, archive,
cache, cancellation, renewal and resource-layout suites. Install Zig 0.13.0 into
`.build/tools` as described in the [test guide](Tests/RemoteArchive/README.md),
then run:

```powershell
python Tests/RemoteArchive/release_gate.py --build
```

After committing the tested source, add `--package` to create and verify binary
and matching source ZIPs. Packaging rejects a dirty Git working tree. The release
gate uses loopback fixtures; real-server and clean-machine acceptance are separate.

```powershell
python Tests/RemoteArchive/test_cli.py --exe "$PWD/.build/msvc/release-candidate/7z.exe"
python Tests/RemoteArchive/test_agent.py --exe "$PWD/.build/msvc/release-candidate/agentcheck.exe"
python Tests/RemoteArchive/test_redirect.py --exe "$PWD/.build/msvc/release-candidate/7z.exe" --agent "$PWD/.build/msvc/release-candidate/agentcheck.exe"
python Tests/RemoteArchive/test_retry.py --exe "$PWD/.build/msvc/release-candidate/7z.exe" --agent "$PWD/.build/msvc/release-candidate/agentcheck.exe"
python Tests/RemoteArchive/build.py --cache-check
python Tests/RemoteArchive/test_disk_cache.py
python Tests/RemoteArchive/test_disk_cache_agent.py --exe "$PWD/.build/msvc/release-candidate/agentcheck.exe"
python Tests/RemoteArchive/test_renewal.py --exe "$PWD/.build/msvc/release-candidate/agentcheck.exe"

# Supply your own local RAR-generation fixtures:
python Tests/RemoteArchive/test_rar_family.py --rar4 'path/to/legacy.rar' --rar5 'path/to/modern.rar'

# Local server for manual File Manager tests:
python Tests/RemoteArchive/serve_fixture.py
```

Recorded validation across the development milestones:

| Suite | Passing scenarios | Coverage |
|---|---:|---|
| Stream/prototype | 72 | Read/Seek, offsets above 4 GiB, HTTP validation, cache, cancellation, and extraction hashes |
| Console | 99 | Local/remote commands, actionable diagnostics, ETag policies, selected extraction, zones, and failure cases |
| File Manager Agent | 60 | Browsing, extraction/testing, passwords, read-only enforcement, format selection, network counters, and ZIP/7z/RAR/ISO estimates |
| Persistent cache | 62 | Source identity, explicit reuse consent, corruption, quotas, locks, safe clearing, interrupted writes, and validation cancellation |
| Cache with real archives | 10 | ZIP/7z extraction hashes, saved-part reuse, independent ETag consent, and GNU/MSVC cache compatibility |
| Compressed RAR estimates | 10 | RAR/RAR5 metadata plans, solid predecessors, encrypted RAR4 headers/data, ETag policies, and extracted hashes |
| Cancellation | 8 | Stalled headers/body during opening/extraction, repeated callback/event cancellation, closed connections, and partial-range rejection |
| RAR family | 8 | Both generations, Auto/shared RAR selection, unknown URL extensions, ETag bypass, and output hashes |

A real MediaFire HTTPS link was also tested with ETag bypass: listing and selected
extraction succeeded, and the extracted file matched the local reference.
Interactive acceptance on the development build covered URL opening, browsing,
selected extraction, cancellation, encrypted opening, cache settings, nested ISO
names, Refresh and manual URL renewal. It exposed a subfolder-restoration bug
that was fixed. See [desktop validation](Notes/26-development-validation.md) for
the tested scope and distinction from broader server compatibility.

See [ETag results](Notes/09-etag-option.md), [RAR-family results](Notes/11-rar-family.md),
and the [full test guide](Tests/RemoteArchive/README.md). Local archive fixtures
and generated artifacts are not required to be committed to the repository.

## Codex Contributions

The remote-archive extension was developed with **Codex, OpenAI's coding
assistant**, under the repository maintainer's direction. Codex contributed:

- Source analysis, feasibility research, integration mapping, and implementation notes.
- The WinHTTP range transport, seekable HTTP stream, memory cache, and tracing tool.
- Console and File Manager integration, remote read-only enforcement, and zone handling.
- Configurable ETag verification, archive type selection, and unified RAR/RAR5 detection.
- MSVC and portable build scripts, controlled HTTP fixtures, integration tests,
  and verification against local reference files.

The maintainer supplied requirements, compatibility examples, and manual GUI
feedback. The original compression algorithms, archive readers, and 7-Zip
application are the work of **Igor Pavlov and upstream contributors**.

## Upstream and Licensing

This repository is based on Igor Pavlov's 7-Zip sources. Refer to
[the upstream source README](DOC/readme.txt) and [license information](DOC/License.txt)
for the original project and component-specific notices, including the unRAR
restriction. Preserve the applicable upstream notices when distributing builds.
