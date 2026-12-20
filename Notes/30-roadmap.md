# Roadmap to Stable v1.0.0 and Beyond

Planning date: December 16, 2026. Baseline: **v1.0.0-rc2** (7-Zip 26.05 engine).

This roadmap orders the remaining work by user impact. Phases 0–4 gate the
stable v1.0.0 release; phase 5 follows it. Each phase lands as its own branch
and pull request, passes the release gate, and adds tests for the new behavior.

Sizes: **S** = hours, **M** = one or two days, **L** = about a week.

## Phase 0 — Quick fixes without behavior changes

| # | Task | Size | Status |
|---|---|---|---|
| 0.1 | Fix the `File ? Renew` encoding glitch in the README | S | Done |
| 0.2 | Replace the `7-Zip-Range-Prototype/1` User-Agent with `7-Zip-Remote/<version>` | S | Done |
| 0.3 | Root `LICENSE` summarizing LGPL and the unRAR restriction | S | Done |
| 0.4 | Issue template that asks for the host name, never the signed URL | S | Done |

## Phase 1 — Connections that work on every network (blocks v1.0.0)

| # | Task | Size | Status |
|---|---|---|---|
| 1.1 | Use the system proxy configuration (Windows 8.1+: system settings, PAC and WPAD; older Windows: the user's static proxy, then WinHTTP's own setting) | M | Done; needs desktop acceptance behind a real proxy |
| 1.2 | Accept pasted URLs as browsers do: trim whitespace, drop the fragment, UTF-8 percent-encode non-ASCII path/query text, convert internationalized host names to Punycode | M | Done |
| 1.3 | Opt-in full-download fallback for servers without byte ranges: never automatic, only after the user confirms a warning (see the design constraints below); temporary file, cancellable, reuses the cache | L | Planned |
| 1.4 | Proxy and Unicode URL integration tests | M | `test_url_input.py` added to the release gate; proxy acceptance is manual |
| 1.5 | Proxy authentication with the signed-in Windows account (NTLM/Negotiate on HTTP 407 only; server authentication stays disabled) | M | Planned |

## Phase 2 — Users understand what is happening (blocks v1.0.0)

| # | Task | Size | Status |
|---|---|---|---|
| 2.1 | Detect HTML pages returned for sharing links and explain how to obtain a direct download link | S | Done |
| 2.2 | Optional host-specific hints for common sharing sites (guidance only; no page scraping or access-control bypass) | S | Planned |
| 2.3 | Typing an `http(s)://` URL into the address bar opens Open URL with that link | M | Planned |
| 2.4 | Drag and drop of a link from a browser | M | Planned |
| 2.5 | Console progress line (downloaded bytes, speed, requests) on stderr | M | Planned |
| 2.6 | Translator template for remote strings; invite community translations | S | Planned |

## Phase 3 — Distribution and trust (blocks v1.0.0)

| # | Task | Size | Status |
|---|---|---|---|
| 3.1 | Code signing (SignPath Foundation, Azure Trusted Signing, or an OV certificate) integrated into the release workflow | M | Needs a maintainer decision |
| 3.2 | Optional installer (Inno Setup or WiX) into its own folder; no file associations by default | M | Planned |
| 3.3 | Opt-in update notification from GitHub Releases (notify only; never auto-download) | M | Planned |
| 3.4 | Submit signed binaries for antivirus false-positive review before announcing | S | Planned |
| 3.5 | winget manifest after the stable release | S | Planned |

## Phase 4 — Stable acceptance

Manual testing on a clean Windows x64 account without build tools:

- **Servers:** GitHub Releases, S3 signed URLs, Cloudflare R2, nginx, Apache,
  IIS, SourceForge mirrors, direct MediaFire links.
- **Formats:** ZIP/ZIP64, solid and non-solid 7z, RAR4/RAR5 (plain and
  encrypted), ISO, TAR, and an archive larger than 4 GiB.
- **Networks:** slow links, interruption mid-transfer, system proxy, PAC script,
  expired link followed by renewal.

Results are recorded in a stable acceptance note before tagging v1.0.0.

## Phase 5 — After v1.0.0

| # | Feature | Size |
|---|---|---|
| 5.1 | Multi-volume archives (`.partN.rar`, `.7z.001`, `.z01`) through `IArchiveOpenVolumeCallback`, one HTTP source per volume sharing the cache, with manual entry for individually signed volume links | L–XL |
| 5.2 | Custom request headers (Authorization, Cookie) for the console, never stored or logged | M |
| 5.3 | Parallel range downloads with a configurable limit | L |
| 5.4 | Resume interrupted extraction using cached parts | M |
| 5.5 | ARM64 builds | M |
| 5.6 | Browser integration through a registered protocol handler | L |
| 5.7 | Documented procedure for merging each upstream 7-Zip release | Ongoing |

## Design constraints for planned items

### 1.3 Full-download fallback requires explicit consent

Downloading the whole archive contradicts the purpose of the project, so the
fallback is never taken silently:

- When the server does not honor byte ranges, the open still fails by default
  with the current diagnostic. The fallback is only offered, never automatic.
- The File Manager shows a warning that the server does not support partial
  downloads and that continuing downloads the entire archive, with its size
  when the server reports one (or a note that the size is unknown). The user
  must confirm; the default button is **Cancel**, and declining leaves the
  current error behavior unchanged.
- The console never falls back without an explicit switch; without it the
  command fails as it does today. There is no interactive prompt that a script
  could block on.
- The consent applies to one open only and is not remembered per host, unless a
  later item adds an explicit, visible setting for it.
- The warning text follows the localization rules (new IDs in
  `RemoteLangStrings.inc`, `Lang/en.ttt`, `Lang/ar.txt`) and contains no URL.
- Loopback tests cover a server without range support: declined (open fails,
  nothing downloaded beyond the probe), accepted (full download, cancellable,
  temporary file removed), and the console with and without the switch.

## Notes on completed items

### 1.1 System proxy

`CHttpRangeSource` opens its WinHTTP session with
`WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY` on Windows 8.1 and later. WinHTTP then
applies the same system proxy, PAC script and WPAD settings as browsers. When
that access type is unavailable, the static proxy and bypass list from the
current user's Internet settings are used, and finally WinHTTP's machine-wide
setting (`netsh winhttp`). Sessions opened for `localhost`, `127.0.0.0/8` or
`[::1]` connect directly, without proxy discovery (WinHTTP does not allow a
per-request proxy override on automatic-proxy sessions). Previously only the
machine-wide setting was read, so most users behind a system proxy could not
connect. Proxy authentication remains unsupported (item 1.5); HTTP 407 keeps
its existing diagnostic.

### 1.2 Pasted URL normalization

`NormalizeHttpUrlInput` runs once on user input, before the disk cache and the
transport see the URL. It removes surrounding whitespace, invisible direction
marks (U+200E/U+200F and the embedding/isolate controls that often surround links
copied from right-to-left text), embedded tabs and line breaks (as browsers do), drops a `#fragment` (never sent to servers),
percent-encodes non-ASCII and space characters in the path and query as UTF-8,
and converts non-ASCII host names with `IdnToAscii`. Existing percent escapes,
reserved characters and signed query strings are preserved byte for byte, so a
URL that was already valid normalizes to itself and keeps its cache identity.
Redirect `Location` values keep the strict ASCII validation.

The panel title now shows the decoded file name (for example, `ملف.zip`)
instead of underscores. Path separators, control characters and bidirectional
override characters are still replaced.

### 2.1 Web page detection

When the server answers the initial probe with an HTML document — `text/html`
or `application/xhtml+xml` with status 200, or a byte range whose first byte
begins markup — the open fails with a message explaining that the link opens a
web page and how to copy a direct download link from the browser. Archives
served with a wrong `text/html` type are still accepted when their first byte
is not markup.

### Validation status

The changes compile cleanly with the portable Zig toolchain (`-Wall -Wextra
-Werror` for the transport). `test_url_input.py` covers Unicode and escaped
paths, spaces, query text, padding and fragments, bidirectional-override titles,
control characters, internationalized host names, HTML pages, mislabeled
archives and the User-Agent. It runs in the Windows release gate; the full gate
must pass on Windows before these items are released.
