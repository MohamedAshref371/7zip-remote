// Headless integration check using the exact Agent/File Manager objects.
#include "../../CPP/7zip/UI/FileManager/StdAfx.h"
#include <stdio.h>
#include <thread>
#include "../../CPP/7zip/UI/Agent/Agent.h"
#include "../../CPP/Common/StringConvert.h"
#include "../../CPP/7zip/UI/Common/RemoteRenewal.h"
#include "../../C/DllSecur.h"
#include "../../CPP/7zip/UI/FileManager/RemoteLang.h"
#include "../../CPP/7zip/UI/FileManager/OpenCallback.h"
#include "../../CPP/7zip/UI/FileManager/ExtractCallback.h"

extern HINSTANCE g_hInstance;
static const wchar_t *g_TestPassword = L"fixture-password";

class CTestCallback Z7_final:
    public IFolderArchiveExtractCallback, public IArchiveOpenCallback,
    public ICryptoGetTextPassword, public CMyUnknownImp
    , public IRemoteProgress, public IArchiveOpenFileProgress, public IRemoteOperationProgress
{
  Z7_COM_UNKNOWN_IMP_6(IFolderArchiveExtractCallback, IArchiveOpenCallback, ICryptoGetTextPassword, IRemoteProgress, IArchiveOpenFileProgress, IRemoteOperationProgress)
  Z7_IFACE_COM7_IMP(IRemoteOperationProgress)
  Z7_IFACE_COM7_IMP(IArchiveOpenFileProgress)
  Z7_IFACE_COM7_IMP(IRemoteProgress)
  Z7_IFACE_COM7_IMP(IProgress)
  Z7_IFACE_COM7_IMP(IArchiveOpenCallback)
  Z7_IFACE_COM7_IMP(IFolderArchiveExtractCallback)
  Z7_IFACE_COM7_IMP(ICryptoGetTextPassword)
public:
  bool Cancel = false;
  bool ShowOpenFiles = false;
  unsigned CancelOpenFile = 0;
  bool Failed = false;
  DWORD CancelStarted = 0;
  unsigned CancelDelay = 0;
  void CancelAfter(unsigned delay) { CancelStarted = GetTickCount(); CancelDelay = delay; }
  bool IsCancelled() const { return Cancel || (CancelDelay && GetTickCount() - CancelStarted >= CancelDelay); }
  bool NetworkDefined = false;
  bool NetworkMonotonic = true;
  UInt64 NetworkBytes = 0, NetworkSize = 0, NetworkRequests = 0;
  bool EstimateDefined = false;
  bool EstimateCaptured = false;
  UInt64 InitialEstimate = 0;
  void PrintNetwork(const char *phase)
  {
    if (NetworkDefined)
      printf("NETWORK %s %llu %llu %llu\n", phase,
          (unsigned long long)NetworkBytes, (unsigned long long)NetworkSize,
          (unsigned long long)NetworkRequests);
    if (NetworkDefined)
      printf("ESTIMATE %s %u %llu\n", phase, EstimateDefined ? 1u : 0u,
          (unsigned long long)InitialEstimate);
  }
  void ResetNetwork()
  {
    NetworkDefined = false;
    NetworkBytes = NetworkSize = NetworkRequests = 0;
    EstimateDefined = EstimateCaptured = false;
    InitialEstimate = 0;
  }
};

Z7_COM7F_IMF(CTestCallback::SetNetworkEstimate(UInt64 bytes, Int32 defined))
{
  EstimateDefined = defined != 0;
  if (EstimateDefined && !EstimateCaptured)
  {
    InitialEstimate = bytes;
    EstimateCaptured = true;
  }
  return S_OK;
}

Z7_COM7F_IMF(CTestCallback::SetCurrentFileName(const wchar_t *name, UInt64 files))
{
  if (ShowOpenFiles)
  {
    printf("OPEN_FILE %llu %s\n", files, UnicodeStringToMultiByte(UString(name), CP_UTF8).Ptr());
    fflush(stdout);
  }
  return IsCancelled() || (CancelOpenFile && files >= CancelOpenFile) ? E_ABORT : S_OK;
}

Z7_COM7F_IMF(CTestCallback::SetOperationStage(UInt32 stage))
{
  printf("STAGE %u\n", stage);
  return IsCancelled() ? E_ABORT : S_OK;
}

Z7_COM7F_IMF(CTestCallback::SetNetworkProgress(UInt64 bytes, UInt64 size, UInt64 requests))
{
  if (NetworkDefined && (bytes < NetworkBytes || requests < NetworkRequests)) NetworkMonotonic = false;
  NetworkDefined = true;
  NetworkBytes = bytes;
  NetworkSize = size;
  NetworkRequests = requests;
  return S_OK;
}

Z7_COM7F_IMF(CTestCallback::SetTotal(UInt64)) { return IsCancelled() ? E_ABORT : S_OK; }
Z7_COM7F_IMF(CTestCallback::SetCompleted(const UInt64 *)) { return IsCancelled() ? E_ABORT : S_OK; }
Z7_COM7F_IMF(CTestCallback::SetTotal(const UInt64 *, const UInt64 *)) { return IsCancelled() ? E_ABORT : S_OK; }
Z7_COM7F_IMF(CTestCallback::SetCompleted(const UInt64 *, const UInt64 *)) { return IsCancelled() ? E_ABORT : S_OK; }
Z7_COM7F_IMF(CTestCallback::AskOverwrite(const wchar_t *, const FILETIME *, const UInt64 *,
    const wchar_t *, const FILETIME *, const UInt64 *, Int32 *answer))
{ *answer = NOverwriteAnswer::kYes; return S_OK; }
Z7_COM7F_IMF(CTestCallback::PrepareOperation(const wchar_t *, Int32, Int32, const UInt64 *)) { return S_OK; }
Z7_COM7F_IMF(CTestCallback::MessageError(const wchar_t *)) { Failed = true; return E_FAIL; }
Z7_COM7F_IMF(CTestCallback::SetOperationResult(Int32 result, Int32))
{ if (result != 0) Failed = true; return S_OK; }
Z7_COM7F_IMF(CTestCallback::CryptoGetTextPassword(BSTR *password))
{ *password = SysAllocString(g_TestPassword); return *password ? S_OK : E_OUTOFMEMORY; }

#define CHECK_HR(call) do { const HRESULT hr_ = (call); if (hr_ != S_OK) { \
  fprintf(stderr, "line %u: HRESULT %08lx\n", __LINE__, (unsigned long)hr_); return 1; } } while (0)
#define CHECK(value) do { if (!(value)) { fprintf(stderr, "line %u: check failed\n", __LINE__); return 1; } } while (0)

static int CheckSelectionPreview(IFolderFolder *folder, const UInt32 *indices,
    UInt32 count, const char *phase, CRemoteSelectionEstimate &estimate)
{
  CMyComPtr<IRemoteSelection> preview;
  CHECK_HR(folder->QueryInterface(IID_IRemoteSelection, (void **)&preview));
  CAgentFolder *spec = static_cast<CAgentFolder *>(folder);
  CHttpInStream *source = spec->_agentSpec->RemoteSource.Spec;
  const UInt64 requests = source ? source->Source.Requests : 0;
  const UInt64 downloaded = source ? source->Source.Downloaded : 0;
  const UInt64 hits = source ? source->CacheHits : 0;
  const UInt64 diskHits = source ? source->DiskCacheHits : 0;
  const HRESULT result = preview->GetSelectionEstimate(indices, count, &estimate);
  CHECK(result == (source ? S_OK : S_FALSE));
  if (!source) { CHECK(estimate.Flags == 0); return 0; }
  for (unsigned i = 0; i < 20; ++i)
  {
    CRemoteSelectionEstimate repeated;
    CHECK_HR(preview->GetSelectionEstimate(indices, count, &repeated));
    CHECK(repeated.Flags == estimate.Flags && repeated.Unpacked == estimate.Unpacked
        && repeated.Download == estimate.Download);
  }
  CHECK(source->Source.Requests == requests && source->Source.Downloaded == downloaded && source->CacheHits == hits
      && source->DiskCacheHits == diskHits);
  printf("PREVIEW %s %u %llu %llu\n", phase, estimate.Flags,
      (unsigned long long)estimate.Unpacked, (unsigned long long)estimate.Download);
  UString files, download;
  RemoteSelectionText(estimate, files, download);
  printf("PREVIEW_TEXT %s | %s\n", UnicodeStringToMultiByte(files, CP_UTF8).Ptr(),
      UnicodeStringToMultiByte(download, CP_UTF8).Ptr());
  return 0;
}

static int CheckSelectionModes(IFolderFolder *root, UInt32 selectedDir)
{
  CRemoteSelectionEstimate directory, flat, empty, limited;
  CHECK(CheckSelectionPreview(root, &selectedDir, 1, "directory", directory) == 0);
  CMyComPtr<IRemoteSelection> preview;
  CHECK_HR(root->QueryInterface(IID_IRemoteSelection, (void **)&preview));
  if (!(directory.Flags & kRemoteSelection)) return 0;
  UInt32 count = 0;
  CHECK_HR(root->GetNumberOfItems(&count));
  CHECK(preview->GetSelectionEstimate(&count, 1, &empty) == E_INVALIDARG);
  CHECK(preview->GetSelectionEstimate(NULL, 1, &empty) == E_INVALIDARG);
  CHECK(preview->GetSelectionEstimate(NULL, 0, NULL) == E_POINTER);
  CHECK(CheckSelectionPreview(root, NULL, 0, "empty", empty) == 0);
  CHECK(empty.Unpacked == 0 && empty.Download == 0);
  CUIntVector large;
  for (unsigned i = 0; i < 4097; ++i) large.Add(selectedDir);
  CHECK(CheckSelectionPreview(root, large.ConstData(), large.Size(), "limited", limited) == 0);
  CHECK(limited.Flags == kRemoteSelection);

  CMyComPtr<IFolderSetFlatMode> mode;
  CHECK_HR(root->QueryInterface(IID_IFolderSetFlatMode, (void **)&mode));
  CHECK_HR(mode->SetFlatMode(1));
  CHECK_HR(root->LoadItems());
  CHECK_HR(root->GetNumberOfItems(&count));
  CUIntVector selected;
  for (UInt32 i = 0; i < count; ++i)
  {
    NWindows::NCOM::CPropVariant name;
    CHECK_HR(root->GetProperty(i, kpidName, &name));
    if (name.vt == VT_BSTR && (wcscmp(name.bstrVal, L"docs") == 0 || wcscmp(name.bstrVal, L"target.txt") == 0))
      selected.Add(i);
  }
  CHECK(!selected.IsEmpty());
  CHECK(CheckSelectionPreview(root, selected.ConstData(), selected.Size(), "flat", flat) == 0);
  CHECK(flat.Unpacked == directory.Unpacked && flat.Download == directory.Download);
  CHECK_HR(mode->SetFlatMode(0));
  CHECK_HR(root->LoadItems());
  return 0;
}

struct CCancelClock
{
  DWORD Started, Owner;
  bool WrongThread;
  CCancelClock(): Started(GetTickCount()), Owner(GetCurrentThreadId()), WrongThread(false) {}
  static bool Check(void *context)
  {
    CCancelClock &self = *static_cast<CCancelClock *>(context);
    if (GetCurrentThreadId() != self.Owner) self.WrongThread = true;
    return GetTickCount() - self.Started >= 200;
  }
};

static int CheckTransportCancel(const wchar_t *url, bool eventMode, unsigned repeats)
{
  DWORD baseline = 0, after = 0;
  CHECK(GetProcessHandleCount(GetCurrentProcess(), &baseline));
  for (unsigned i = 0; i <= repeats; ++i)
  {
    CCancelClock clock;
    HANDLE event = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(event);
    std::thread timer;
    if (eventMode) timer = std::thread([event]() { Sleep(200); SetEvent(event); });
    HRESULT result;
    bool cancelledMessage = false, emptyRange = false;
    {
      NWindows::CHttpRangeSource source;
      NWindows::CHttpRangeOptions options;
      options.TimeoutMs = 10000;
      options.RequestDeadlineMs = 10000;
      if (eventMode) options.CancelEvent = event;
      else { options.CancelCheck = CCancelClock::Check; options.CancelContext = &clock; }
      result = source.Open(url, options);
      std::vector<unsigned char> data;
      if (result == S_OK) result = source.Fetch(0, (unsigned)(source.Size < 262144 ? source.Size : 262144), data);
      cancelledMessage = source.Error == "Cancelled.";
      emptyRange = data.empty();
    }
    if (timer.joinable()) timer.join();
    CloseHandle(event);
    CHECK(result == E_ABORT && cancelledMessage && emptyRange);
    CHECK(!clock.WrongThread);
    CHECK(GetTickCount() - clock.Started < 1500);
  }
  // Diagnostic only: process-wide counts include WinHTTP-retained internal
  // events, also observed in a minimal WinHTTP-only client. The Python fixture
  // asserts that every blocked socket is closed; each request drains its final
  // HANDLE_CLOSING callback before releasing the context and read buffers.
  CHECK(GetProcessHandleCount(GetCurrentProcess(), &after));
  printf("CANCEL_CHECK %u %lu %lu\n", repeats + 1, (unsigned long)baseline, (unsigned long)after);
  return 0;
}

static int CheckTransportRetry(int argc, wchar_t **argv)
{
  NWindows::CHttpRangeSource source;
  NWindows::CHttpRangeOptions options;
  for (int i = 3; i < argc; ++i)
  {
    if (wcsncmp(argv[i], L"--retry-timeout-ms=", 19) == 0) options.TimeoutMs = _wtoi(argv[i] + 19);
    if (wcsncmp(argv[i], L"--retry-deadline-ms=", 20) == 0) options.RequestDeadlineMs = (unsigned)_wtoi(argv[i] + 20);
    if (wcscmp(argv[i], L"--skip-http-etag") == 0) options.SkipETagVerification = true;
  }
  HRESULT result = source.Open(argv[1], options);
  std::vector<unsigned char> data;
  if (result == S_OK) result = source.Fetch(0, 262144, data);
  if (result == S_OK)
  {
    CHECK(source.Error.empty() && data.size() == 262144);
    for (size_t i = 0; i < data.size(); ++i) CHECK(data[i] == i % 251);
  }
  else
  {
    CHECK(data.empty() && !source.Error.empty());
    CHECK(source.Fetch(0, 1, data) == E_UNEXPECTED);
  }
  printf("RETRY_TRANSPORT %08lx %llu %llu %u\n", (unsigned long)result,
      source.Requests, source.Downloaded, source.Status);
  printf("%s\n", source.Error.c_str());
  return result == S_OK ? 0 : 1;
}

static int CheckNetworkSync()
{
  CHECK(RemoteSelectionSize(0) == L"0 B");
  CHECK(RemoteSelectionSize(1024) == L"1.0 KiB");
  CHECK(RemoteSelectionSize((UInt64)1 << 60) == L"1.0 EiB");
  CHttpInStream stream;
  stream.Source.Size = ((UInt64)1 << 40) + 123;
  UInt64 estimate;
  std::vector<CHttpReadRange> ranges = {{1, 2}, {1, 2}, {262140, 8}};
  CHECK(stream.EstimateMissingBytes(ranges, estimate) && estimate == 524288);
  ranges = {{stream.Source.Size - 1, 1}};
  CHECK(stream.EstimateMissingBytes(ranges, estimate) && estimate == 123);
  ranges = {{stream.Source.Size, 1}};
  CHECK(!stream.EstimateMissingBytes(ranges, estimate));
  ranges = {{(UInt64)0 - 1, 2}};
  CHECK(!stream.EstimateMissingBytes(ranges, estimate));
  ranges.clear();
  CHECK(stream.EstimateMissingBytes(ranges, estimate) && estimate == 0);
  COpenArchiveCallback open;
  const UInt64 referenceSize = 1000000;
  CHECK_HR(open.Open_SetTotal(NULL, &referenceSize));
  CHECK(open.ProgressDialog.Sync._filesProgressMode
      && open.ProgressDialog.Sync._totalFiles == (UInt64)(Int64)-1);
  COpenCallbackImp *bridge = new COpenCallbackImp;
  CMyComPtr<IArchiveOpenCallback> bridgeRef = bridge;
  bridge->Callback = &open;
  CMyComPtr<IRemoteProgress> progress;
  CHECK_HR(bridgeRef.QueryInterface(IID_IRemoteProgress, &progress));
  CHECK_HR(progress->SetNetworkProgress(123, 456, 2));
  CHECK(open.ProgressDialog.Sync._networkDefined);
  CHECK(open.ProgressDialog.Sync._networkBytes == 123);
  CHECK(open.ProgressDialog.Sync._networkSize == 456);
  CHECK(open.ProgressDialog.Sync._networkRequests == 2);
  CHECK(open.ProgressDialog.Sync._completedBytes == 0);
  CHECK_HR(progress->SetNetworkEstimate(200, 1));
  CHECK(open.ProgressDialog.Sync._networkEstimateDefined && open.ProgressDialog.Sync._networkEstimate == 200);
  CMyComPtr<IRemoteOperationProgress> stages;
  CHECK_HR(bridgeRef.QueryInterface(IID_IRemoteOperationProgress, &stages));
  CHECK_HR(stages->SetOperationStage(NWindows::kHttpConnecting));
  CHECK(open.ProgressDialog.Sync._status == L"Connecting to archive");
  CHECK(open.ProgressDialog.Sync._lastDiscovered);
  CHECK_HR(stages->SetOperationStage(NWindows::kHttpCheckingCache));
  CHECK(open.ProgressDialog.Sync._status == L"Checking saved archive parts");
  CHECK_HR(stages->SetOperationStage(NWindows::kHttpReadingHeaders));
  CMyComPtr<IArchiveOpenFileProgress> names;
  CHECK_HR(bridgeRef.QueryInterface(IID_IArchiveOpenFileProgress, &names));
  CHECK_HR(names->SetCurrentFileName(L"docs/\x0645\x0644\x0641.txt", 7));
  CHECK(open.ProgressDialog.Sync._filePath == L"docs/\x0645\x0644\x0641.txt");
  CHECK(open.ProgressDialog.Sync._status == L"Reading archive headers");
  CHECK(open.ProgressDialog.Sync._curFiles == 7);
  CHECK(open.ProgressDialog.Sync._filesProgressMode);
  CHECK(open.ProgressDialog.Sync._totalFiles == (UInt64)(Int64)-1);
  open.ProgressDialog.Sync.Set_Stopped(true);
  CHECK(names->SetCurrentFileName(L"next", 8) == E_ABORT);
  bridge->Callback = NULL;
  CHECK_HR(names->SetCurrentFileName(L"closed", 9));

  CExtractCallbackImp *extract = new CExtractCallbackImp;
  CMyComPtr<IFolderArchiveExtractCallback> extractRef = extract;
  CProgressDialog dialog;
  extract->ProgressDialog = &dialog;
  CHECK_HR(extractRef.QueryInterface(IID_IRemoteProgress, &progress));
  CHECK_HR(extractRef.QueryInterface(IID_IRemoteOperationProgress, &stages));
  CHECK_HR(stages->SetOperationStage(NWindows::kHttpExtracting));
  CHECK(dialog.Sync._status == L"Extracting selected files" && !dialog.Sync._lastDiscovered);
  CHECK_HR(stages->SetOperationStage(NWindows::kHttpTesting));
  CHECK(dialog.Sync._status == L"Testing selected files");
  CHECK_HR(progress->SetNetworkProgress(789, 1024, 3));
  CHECK(dialog.Sync._networkBytes == 789 && dialog.Sync._networkRequests == 3);
  CHECK(dialog.Sync._networkSize == 1024 && dialog.Sync._completedBytes == 0);
  CHECK_HR(progress->SetNetworkEstimate(1000, 1));
  CHECK(dialog.Sync._networkEstimateDefined && dialog.Sync._networkEstimate == 1000);
  CHECK_HR(progress->SetNetworkEstimate(0, 0));
  CHECK(!dialog.Sync._networkEstimateDefined);
  return 0;
}

static int CheckExactStream(const wchar_t *url, const wchar_t *cachePath, bool disk, bool slice = false)
{
  CHttpInStream stream;
  NWindows::CHttpRangeOptions options;
  options.ExactReads = true;
  options.DiskCache.Enabled = disk;
  options.DiskCache.Directory = cachePath;
  CHECK_HR(stream.Open(url, options));
  CHECK(stream.DiskCache.Enabled() == disk);
  CHECK(stream.Source.Downloaded == 1);
  std::vector<Byte> data(300000);
  UInt32 done;
  auto read = [&](UInt64 offset, UInt32 count, UInt32 expected) -> int
  {
    CHECK_HR(static_cast<IInStream *>(&stream)->Seek(offset, STREAM_SEEK_SET, NULL));
    CHECK_HR(static_cast<IInStream *>(&stream)->Read(data.data(), count, &done));
    CHECK(done == expected);
    for (UInt32 i = 0; i < done; ++i) CHECK(data[i] == (Byte)(offset + i));
    return 0;
  };
  if (slice)
  {
    CHECK(read(101, 1, 1) == 0);
    CHECK(read(99, 7, 1) == 0);
    CHECK(read(100, 6, 1) == 0);
    CHECK(read(101, 5, 1) == 0);
    CHECK(read(102, 4, 1) == 0);
    CHECK(read(103, 3, 3) == 0);
    CHECK(stream.Source.Downloaded == 1 && stream.DiskCacheHits == 5);
    UInt64 estimate;
    CHECK(stream.EstimateMissingBytes({{97, 10}, {97, 10}}, estimate) && estimate == 2);
    printf("EXACT_DISK_SLICE_OK\n");
    return 0;
  }
  CHECK(read(100, 3, 3) == 0);
  const UInt64 firstBytes = stream.Source.Downloaded;
  if (!disk) CHECK(firstBytes == 4);
  CHECK(read(101, 1, 1) == 0); // Interior cache hit must use the right offset.
  CHECK(stream.Source.Downloaded == firstBytes);
  CHECK(read(98, 8, 2) == 0); // Stop at a cached interval, don't download it again.
  CHECK(read(100, 6, 3) == 0);
  CHECK(read(103, 3, 3) == 0);
  if (!disk) CHECK(stream.Source.Downloaded == 9);
  UInt64 estimate;
  CHECK(stream.EstimateMissingBytes({{97, 10}, {97, 10}, {100, 2}}, estimate) && estimate == 2);
  CHECK(read(262143, 3, 3) == 0); // Cross the old fixed block boundary.
  CHECK(read(500000, 300000, 262144) == 0); // Upper cap, never a lower bound.
  CHECK(read(stream.Source.Size - 2, 10, 2) == 0);
  CHECK(read(stream.Source.Size, 1, 0) == 0);
  CHECK(read(0, 0, 0) == 0);
  if (!disk) CHECK(stream.Source.Downloaded == 262158);
  printf("EXACT_DISK %llu %llu\n", stream.Source.Downloaded, stream.DiskCacheHits);
  printf("EXACT_STREAM_OK\n");
  return 0;
}

static int CheckLanguages(int argc, wchar_t **argv)
{
  unsigned files = 0, arabic = 0;
  for (int i = 2; i < argc; ++i)
  {
    CHECK(g_Lang.Open(argv[i], "7-Zip"));
    ++files;
    if (wcscmp(g_Lang.Get(1), L"Arabic") == 0)
    {
      ++arabic;
      CHECK(RemoteLang(L"Open URL") == L"\u0641\u062a\u062d \u0631\u0627\u0628\u0637");
#define REMOTE_LANG(id, text) CHECK(g_Lang.Get(id) && RemoteLang(text) == g_Lang.Get(id));
#include "../../CPP/7zip/UI/FileManager/RemoteLangStrings.inc"
#undef REMOTE_LANG
      CHECK(RemoteLangMessage(L"Network request failed. Check your connection and reopen the archive. (HTTP 403)")
          == RemoteLang(L"Network request failed. Check your connection and reopen the archive.") + L" (HTTP 403)");
      CHECK(RemoteLangMessage(L"Unexpected HTTP status 418. Use a direct archive download URL that supports partial downloads. (HTTP 418)")
          == RemoteLangFormat(L"Unexpected HTTP status {0}. Use a direct archive download URL that supports partial downloads.", UString(L"418")) + L" (HTTP 418)");
      CHECK(RemoteLang(L"C:\\private\\Open URL") == L"C:\\private\\Open URL");
    }
    else if (wcscmp(g_Lang.Get(1), L"English") != 0)
      CHECK(RemoteLang(L"Open URL") == L"Open URL");
  }
  CHECK(files == 93 && arabic == 1);
  g_Lang.Clear();
  CHECK(RemoteLang(L"Open URL") == L"Open URL"); // Missing Lang directory / explicit English.
  CHECK(RemoteLangFormat(L"Used: {0} in {1} saved archives", UString(L"{1}"), UString(L"2"))
      == L"Used: {1} in 2 saved archives"); // Never expand tokens in inserted values.
  printf("PASS real CLang parser, Arabic lookup, English fallback, HTTP diagnostics and placeholders (%u files).\n", files);
  return 0;
}

int __cdecl wmain(int argc, wchar_t **argv)
{
  if (argc < 3) return 2;
  g_hInstance = GetModuleHandleW(NULL);
  My_SetDefaultDllDirectories();
  if (wcscmp(argv[1], L"--language-check") == 0) return CheckLanguages(argc, argv);
  CHECK(CheckNetworkSync() == 0);
  if (argc > 3 && wcscmp(argv[3], L"--exact-stream-check") == 0)
    return CheckExactStream(argv[1], argv[2], false);
  if (argc > 3 && wcscmp(argv[3], L"--exact-disk-stream-check") == 0)
    return CheckExactStream(argv[1], argv[2], true);
  if (argc > 3 && wcscmp(argv[3], L"--exact-disk-slice-check") == 0)
    return CheckExactStream(argv[1], argv[2], true, true);
  const bool remote = IsHttpArchiveUrl(UString(argv[1]));
  CArchiveFolderManager *manager = new CArchiveFolderManager;
  CMyComPtr<IFolderManager> managerRef = manager;
  const wchar_t *arcFormat = L"";
  bool rarFamilyCheck = false;
  bool estimateArchiveCheck = false;
  bool selectionCheck = false;
  bool cacheRefreshCheck = false;
  const wchar_t *renewUrl = NULL;
  bool renewConsent = false, renewFails = false, renewReuse = false, expireCheck = false, renewCancel = false;
  bool selectionAds = false;
  NWindows::CHttpDiskCacheOptions cacheOptions;
  const wchar_t *skipItem = NULL;
  unsigned cancelOpenMs = 0, cancelExtractMs = 0, transportRepeats = 0;
  unsigned cancelOpenFile = 0;
  bool showOpenFiles = false;
  bool cancelEventMode = false;
  for (int i = 3; i < argc; ++i)
  {
    if (wcsncmp(argv[i], L"--cache-dir=", 12) == 0) { cacheOptions.Enabled = true; cacheOptions.Directory = argv[i] + 12; }
    if (wcsncmp(argv[i], L"--cache-limit=", 14) == 0) cacheOptions.MaxBytes = _wcstoui64(argv[i] + 14, NULL, 10);
    if (wcsncmp(argv[i], L"--cache-reuse=", 14) == 0) cacheOptions.ReuseId = argv[i] + 14;
    if (wcsncmp(argv[i], L"--renew-url=", 12) == 0) renewUrl = argv[i] + 12;
    if (wcscmp(argv[i], L"--renew-consent") == 0) renewConsent = true;
    if (wcscmp(argv[i], L"--renew-cancel") == 0) renewCancel = true;
    if (wcscmp(argv[i], L"--renew-fails") == 0) renewFails = true;
    if (wcscmp(argv[i], L"--renew-reuse") == 0) renewReuse = true;
    if (wcscmp(argv[i], L"--expire-check") == 0) expireCheck = true;
    if (wcscmp(argv[i], L"--cache-refresh-check") == 0) cacheRefreshCheck = true;
    if (wcscmp(argv[i], L"--cache-trust") == 0) cacheOptions.AllowUnverified = true;
    if (wcscmp(argv[i], L"--transport-retry-check") == 0)
      return CheckTransportRetry(argc, argv);
    if (wcscmp(argv[i], L"--transport-deadline-check") == 0)
    {
      NWindows::CHttpRangeSource source;
      NWindows::CHttpRangeOptions options;
      options.TimeoutMs = 10000;
      options.RequestDeadlineMs = 250;
      const DWORD started = GetTickCount();
      CHECK(source.Open(argv[1], options) == HRESULT_FROM_WIN32(ERROR_TIMEOUT));
      CHECK(GetTickCount() - started < 1500);
      CHECK(source.Requests >= 2 && source.Requests <= 4);
      printf("REDIRECT_DEADLINE_OK\n");
      return 0;
    }
    if (wcscmp(argv[i], L"--skip-http-etag") == 0) manager->SetSkipHttpETag(true);
    if (wcscmp(argv[i], L"--exact-http-reads") == 0) manager->SetExactHttpReads(true);
    if (wcscmp(argv[i], L"--full-http-download") == 0) manager->SetFullHttpDownload(true);
    if (wcsncmp(argv[i], L"--http-block-kib=", 17) == 0)
      manager->SetHttpBlockSize((unsigned)_wtoi(argv[i] + 17) << 10);
    if (wcsncmp(argv[i], L"--format=", 9) == 0) arcFormat = argv[i] + 9;
    if (wcscmp(argv[i], L"--rar-family-check") == 0) rarFamilyCheck = true;
    if (wcscmp(argv[i], L"--estimate-archive-check") == 0) estimateArchiveCheck = true;
    if (wcscmp(argv[i], L"--selection-check") == 0) selectionCheck = true;
    if (wcscmp(argv[i], L"--selection-ads-check") == 0) selectionAds = true;
    if (wcsncmp(argv[i], L"--password=", 11) == 0) g_TestPassword = argv[i] + 11;
    if (wcsncmp(argv[i], L"--skip-item=", 12) == 0) skipItem = argv[i] + 12;
    if (wcsncmp(argv[i], L"--cancel-open-ms=", 17) == 0) cancelOpenMs = (unsigned)_wtoi(argv[i] + 17);
    if (wcsncmp(argv[i], L"--cancel-extract-ms=", 20) == 0) cancelExtractMs = (unsigned)_wtoi(argv[i] + 20);
    if (wcsncmp(argv[i], L"--transport-repeats=", 20) == 0) transportRepeats = (unsigned)_wtoi(argv[i] + 20);
    if (wcscmp(argv[i], L"--cancel-event") == 0) cancelEventMode = true;
    if (wcscmp(argv[i], L"--open-file-progress") == 0) showOpenFiles = true;
    if (wcsncmp(argv[i], L"--cancel-open-file=", 19) == 0) cancelOpenFile = (unsigned)_wtoi(argv[i] + 19);
  }
  if (transportRepeats) return CheckTransportCancel(argv[1], cancelEventMode, transportRepeats);
  manager->SetHttpCacheOptions(cacheOptions);
  CMyComPtr<IFolderFolder> folder;
  {
    CTestCallback *callback = new CTestCallback;
    CMyComPtr<IProgress> progress = callback;
    callback->ShowOpenFiles = showOpenFiles;
    callback->CancelOpenFile = cancelOpenFile;
    if (argc > 3 && wcscmp(argv[3], L"cancel") == 0) callback->Cancel = true;
    if (cancelOpenMs) callback->CancelAfter(cancelOpenMs);
    const HRESULT result = managerRef->OpenFolderFile(NULL, argv[1], arcFormat, &folder, progress);
    if (result != S_OK)
    {
      fprintf(stderr, "Open HRESULT %08lx\n", (unsigned long)result);
      fprintf(stderr, "%s\n", UnicodeStringToMultiByte(manager->GetRemoteError(), CP_UTF8).Ptr());
      UInt64 fullSize = 0;
      bool fullSizeKnown = false;
      if (manager->GetRemoteRangesUnsupported(fullSize, fullSizeKnown))
        fprintf(stderr, "RANGES_UNSUPPORTED %llu %u\n", (unsigned long long)fullSize, fullSizeKnown ? 1u : 0u);
      return result == E_ABORT ? 3 : 1;
    }
    callback->Cancel = true;
    CHECK(callback->NetworkMonotonic);
    CHECK(callback->NetworkDefined == remote);
    callback->PrintNetwork("open");
    if (remote)
      printf("FULL_DOWNLOAD %u\n", static_cast<CAgentFolder *>((IFolderFolder *)folder)
          ->_agentSpec->RemoteSource.Spec->Source.IsFullDownload() ? 1u : 0u);
  } // Destroy the open callback before subsequent reads: no retained raw pointer.
  CHECK_HR(folder->LoadItems());
  if (showOpenFiles)
  {
    CMyComPtr<IFolderFolder> restored;
    CHECK_HR(BindRemoteArchivePath(folder, L"docs\\", restored));
    CHECK_HR(restored->LoadItems());
    CHECK_HR(BindRemoteArchivePath(folder, L"docs/", restored));
    CHECK(BindRemoteArchivePath(folder, L"docs/missing/", restored) != S_OK && !restored);
    CHECK_HR(BindRemoteArchivePath(folder, UString(), restored));
    CHECK(restored == folder);
    printf("RESTORE_PATH_OK\n");
  }
  if (renewUrl)
  {
    CMyComPtr<IRemoteCacheStatus> oldCache;
    CHECK_HR(folder.QueryInterface(IID_IRemoteCacheStatus, &oldCache));
    CMyComBSTR oldStatus, oldId;
    CHECK_HR(oldCache->GetCacheStatus(&oldStatus, &oldId));
    if (expireCheck)
    {
      auto *spec = static_cast<CAgentFolder *>((IFolderFolder *)folder)->_agentSpec->RemoteSource.Spec;
      std::vector<unsigned char> bytes;
      CHECK(spec->Source.Fetch(12345, 1, bytes) != S_OK);
      UInt32 status = 0;
      CHECK_HR(oldCache->GetRemoteHttpStatus(&status));
      CHECK(IsRenewableHttpStatus(status));
      printf("EXPIRED %u\n", status);
    }
    const auto renewed = RemoteRenewalCacheOptions(cacheOptions,
        oldId ? std::wstring((const wchar_t *)oldId) : std::wstring(), renewConsent);
    CHECK(renewed.AllowUnverified == (cacheOptions.Enabled && renewConsent && oldId && *oldId));
    CRemoteCacheRefreshScope handoff(folder);
    manager->SetHttpCacheOptions(renewed);
    CMyComPtr<IFolderFolder> replacement;
    CTestCallback *callback = new CTestCallback;
    CMyComPtr<IProgress> progress = callback;
    callback->Cancel = renewCancel;
    const HRESULT result = managerRef->OpenFolderFile(NULL, renewUrl, arcFormat, &replacement, progress);
    if (renewFails)
    {
      CHECK(result != S_OK);
      replacement.Release();
      handoff.Restore();
      CMyComBSTR restoredStatus, restoredId;
      CHECK_HR(oldCache->GetCacheStatus(&restoredStatus, &restoredId));
      CHECK(wcscmp(oldStatus, restoredStatus) == 0 && wcscmp(oldId, restoredId) == 0);
      manager->SetHttpCacheOptions(cacheOptions);
      printf("RENEW_ROLLBACK_OK\n");
    }
    else
    {
      CHECK_HR(result);
      CMyComPtr<IRemoteCacheStatus> current;
      CHECK_HR(replacement.QueryInterface(IID_IRemoteCacheStatus, &current));
      CMyComBSTR status, id;
      CHECK_HR(current->GetCacheStatus(&status, &id));
      if (cacheOptions.Enabled)
      {
        if (!id || !*id)
          fwprintf(stderr, L"Renewal cache status: %ls\n", status ? (const wchar_t *)status : L"unavailable");
        CHECK(id && *id);
        CHECK((wcscmp(oldId, id) == 0) == renewReuse);
      }
      folder = replacement;
      handoff.Commit();
      printf("RENEW_OK %u\n", renewReuse ? 1u : 0u);
    }
    CHECK_HR(folder->LoadItems());
    if (renewFails && expireCheck)
    {
      CMyComPtr<IFolderFolder> savedDocs;
      CHECK_HR(folder->BindToFolder(L"docs", &savedDocs));
      CHECK_HR(savedDocs->LoadItems());
      UInt32 count = 0;
      CHECK_HR(savedDocs->GetNumberOfItems(&count));
      CHECK(count > 0);
      printf("RENEW_EXPIRED_VIEW_PRESERVED\n");
      return 0; // An expired original URL cannot be made downloadable by rollback.
    }
  }
  if (cacheRefreshCheck)
  {
    for (unsigned iteration = 0; iteration < 3; ++iteration)
    {
      CMyComPtr<IRemoteCacheStatus> oldCache;
      CHECK_HR(folder.QueryInterface(IID_IRemoteCacheStatus, &oldCache));
      CMyComBSTR oldStatus, oldId;
      CHECK_HR(oldCache->GetCacheStatus(&oldStatus, &oldId));
      CHECK(oldId && *oldId);
      CRemoteCacheRefreshScope refresh(folder);
      CMyComPtr<IFolderFolder> replacement;
      CTestCallback *callback = new CTestCallback;
      CMyComPtr<IProgress> progress = callback;
      CHECK_HR(managerRef->OpenFolderFile(NULL, argv[1], arcFormat, &replacement, progress));
      const bool verified = wcscmp(oldStatus, L"Cache verified") == 0;
      CHECK(!verified || callback->NetworkBytes == 1);
      CMyComPtr<IRemoteCacheStatus> newCache;
      CHECK_HR(replacement.QueryInterface(IID_IRemoteCacheStatus, &newCache));
      CMyComBSTR status, id;
      CHECK_HR(newCache->GetCacheStatus(&status, &id));
      CHECK(wcscmp(oldId, id) == 0 && wcscmp(status, oldStatus) == 0);
      folder = replacement;
      refresh.Commit();
      CHECK_HR(folder->LoadItems());
    }
    for (unsigned failure = 0; failure < 2; ++failure)
    {
      CMyComPtr<IRemoteCacheStatus> previous;
      CHECK_HR(folder.QueryInterface(IID_IRemoteCacheStatus, &previous));
      CMyComBSTR previousStatus, previousId;
      CHECK_HR(previous->GetCacheStatus(&previousStatus, &previousId));
      {
        CRemoteCacheRefreshScope refresh(folder);
        CMyComPtr<IFolderFolder> rejected;
        CTestCallback *callback = new CTestCallback;
        CMyComPtr<IProgress> progress = callback;
        callback->Cancel = failure == 0;
        CHECK(managerRef->OpenFolderFile(NULL, argv[1], failure ? L"iso" : arcFormat,
            &rejected, progress) != S_OK);
        rejected.Release();
      }
      CMyComPtr<IRemoteCacheStatus> restored;
      CHECK_HR(folder.QueryInterface(IID_IRemoteCacheStatus, &restored));
      CMyComBSTR status, id;
      CHECK_HR(restored->GetCacheStatus(&status, &id));
      CHECK(wcscmp(status, previousStatus) == 0 && wcscmp(id, previousId) == 0);
      CHECK_HR(folder->LoadItems());
    }
    printf("CACHE_REFRESH_OK 3 rollback 2\n");
  }
  NWindows::NCOM::CPropVariant readOnly;
  CHECK_HR(folder->GetFolderProperty(kpidReadOnly, &readOnly));
  CHECK(readOnly.vt == VT_BOOL);
  if (remote) CHECK(readOnly.boolVal != VARIANT_FALSE);

  if (rarFamilyCheck || estimateArchiveCheck)
  {
    CMyComPtr<IGetFolderArcProps> getProps;
    CHECK_HR(folder.QueryInterface(IID_IGetFolderArcProps, &getProps));
    CMyComPtr<IFolderArcProps> props;
    CHECK_HR(getProps->GetFolderArcProps(&props));
    NWindows::NCOM::CPropVariant type;
    CHECK_HR(props->GetArcProp(0, kpidType, &type));
    CHECK(type.vt == VT_BSTR);
    const UString typeName(type.bstrVal);
    CHECK(typeName.IsEqualTo_Ascii_NoCase("rar") || typeName.IsEqualTo_Ascii_NoCase("rar5")
        || (estimateArchiveCheck && typeName.IsEqualTo_Ascii_NoCase("iso")));
    printf("Handler=%s\n", UnicodeStringToMultiByte(typeName, CP_UTF8).Ptr());
    UInt32 count = 0;
    CHECK_HR(folder->GetNumberOfItems(&count));
    CHECK(count != 0);
    CUIntVector indices;
    for (UInt32 i = 0; i < count; ++i)
    {
      NWindows::NCOM::CPropVariant name;
      CHECK_HR(folder->GetProperty(i, kpidName, &name));
      if (skipItem && name.vt == VT_BSTR && wcscmp(name.bstrVal, skipItem) == 0) continue;
      indices.Add(i);
    }
    if (estimateArchiveCheck)
    {
      // Check the actual metadata plan for the last data-bearing engine item,
      // independently of HTTP cache hits for small compressed fixtures.
      CAgentFolder *spec = static_cast<CAgentFolder *>((IFolderFolder *)folder);
      IInArchive *engine = spec->_agentSpec->GetArchive();
      CMyComPtr<IArchiveReadRanges> plan;
      CHECK_HR(engine->QueryInterface(IID_IArchiveReadRanges, (void **)&plan));
      UInt32 numItems = 0;
      CHECK_HR(engine->GetNumberOfItems(&numItems));
      for (UInt32 i = numItems; i > 0; --i)
      {
        NWindows::NCOM::CPropVariant dir, size;
        CHECK_HR(engine->GetProperty(i - 1, kpidIsDir, &dir));
        CHECK_HR(engine->GetProperty(i - 1, kpidSize, &size));
        if (dir.vt != VT_BOOL || dir.boolVal || size.vt != VT_UI8 || !size.uhVal.QuadPart) continue;
        CRemoteReadRangeSink *sink = new CRemoteReadRangeSink;
        CMyComPtr<IArchiveReadRangeSink> sinkRef = sink;
        const HRESULT result = plan->GetItemReadRanges(i - 1, sinkRef);
        printf("READ_PLAN %u %u\n", result == S_OK ? 1u : 0u, (unsigned)sink->Ranges.size());
        for (size_t j = 0; j < sink->Ranges.size(); ++j)
          printf("READ_RANGE %llu %llu\n", (unsigned long long)sink->Ranges[j].Start,
              (unsigned long long)sink->Ranges[j].Size);
        break;
      }
    }
    CMyComPtr<IArchiveFolder> archive;
    CHECK_HR(folder.QueryInterface(IID_IArchiveFolder, &archive));
    CTestCallback *extract = new CTestCallback;
    CMyComPtr<IFolderArchiveExtractCallback> callback = extract;
    CHECK_HR(archive->Extract(indices.ConstData(), indices.Size(), 0, 0, NExtract::NPathMode::kFullPaths,
        NExtract::NOverwriteMode::kOverwrite, argv[2], 0, callback));
    CHECK(!extract->Failed);
    extract->PrintNetwork("extract");
    extract->ResetNetwork();
    CHECK_HR(archive->Extract(indices.ConstData(), indices.Size(), 0, 0, NExtract::NPathMode::kFullPaths,
        NExtract::NOverwriteMode::kOverwrite, argv[2], 1, callback));
    CHECK(!extract->Failed);
    extract->PrintNetwork("test");
    printf("RAR-family browse/extract/test checks passed.\n");
    return 0;
  }

  CMyComPtr<IFolderFolder> docs;
  if (selectionCheck)
  {
    UInt32 rootCount = 0;
    CHECK_HR(folder->GetNumberOfItems(&rootCount));
    bool found = false;
    for (UInt32 i = 0; i < rootCount; ++i)
    {
      NWindows::NCOM::CPropVariant name;
      CHECK_HR(folder->GetProperty(i, kpidName, &name));
      if (name.vt == VT_BSTR && wcscmp(name.bstrVal, L"docs") == 0)
      {
        CHECK(CheckSelectionModes(folder, i) == 0);
        found = true;
        break;
      }
    }
    CHECK(found);
  }
  CHECK_HR(folder->BindToFolder(L"docs", &docs));
  CHECK(docs);
  CHECK_HR(docs->LoadItems());
  UInt32 count = 0;
  CHECK_HR(docs->GetNumberOfItems(&count));
  CHECK(count != 0);
  UInt32 selected = count;
  for (UInt32 i = 0; i < count; ++i)
  {
    NWindows::NCOM::CPropVariant name;
    CHECK_HR(docs->GetProperty(i, kpidName, &name));
    if (name.vt == VT_BSTR && wcscmp(name.bstrVal, L"target.txt") == 0) selected = i;
  }
  CHECK(selected < count);
  CRemoteSelectionEstimate beforePreview;
  CHECK(CheckSelectionPreview(docs, &selected, 1, "before", beforePreview) == 0);
  if (selectionCheck)
  {
    const UInt32 duplicates[] = {selected, selected};
    CRemoteSelectionEstimate duplicate;
    CHECK(CheckSelectionPreview(docs, duplicates, 2, "duplicate", duplicate) == 0);
    CHECK(duplicate.Unpacked == beforePreview.Unpacked && duplicate.Download == beforePreview.Download);
  }
  CMyComPtr<IFolderOperations> operations;
  CHECK_HR(docs.QueryInterface(IID_IFolderOperations, &operations));
  if (remote)
  {
    CHECK(operations->Delete(&selected, 1, NULL) == E_NOTIMPL);
    CHECK(operations->Rename(selected, L"renamed.txt", NULL) == E_NOTIMPL);
    CHECK(operations->CreateFolder(L"new-folder", NULL) == E_NOTIMPL);
    CHECK(operations->CopyFromFile(selected, L"does-not-exist", NULL) == E_NOTIMPL);
  }
  CMyComPtr<IFolderSetZoneIdMode> zone;
  CHECK_HR(docs.QueryInterface(IID_IFolderSetZoneIdMode, &zone));
  CHECK_HR(zone->SetZoneIdMode(NExtract::NZoneIdMode::kAll));
  CMyComPtr<IArchiveFolder> archive;
  CHECK_HR(docs.QueryInterface(IID_IArchiveFolder, &archive));
  CTestCallback *extract = new CTestCallback;
  CMyComPtr<IFolderArchiveExtractCallback> callback = extract;
  if (cancelExtractMs)
  {
    printf("EXTRACT_READY\n");
    fflush(stdout);
    CHECK(getchar() == 'g');
    extract->CancelAfter(cancelExtractMs);
  }
  const HRESULT extraction = archive->Extract(&selected, 1, selectionAds ? 1 : 0, 0, NExtract::NPathMode::kNoPaths,
      NExtract::NOverwriteMode::kOverwrite, argv[2], 0, callback);
  if (cancelExtractMs)
  {
    CHECK(extraction == E_ABORT);
    printf("Cancelled.\n");
    return 3;
  }
  CHECK_HR(extraction);
  CHECK(!extract->Failed);
  CHECK(extract->NetworkMonotonic && extract->NetworkDefined == remote);
  extract->PrintNetwork("extract");
  CRemoteSelectionEstimate afterPreview;
  CHECK(CheckSelectionPreview(docs, &selected, 1, "after", afterPreview) == 0);
  CHECK(afterPreview.Unpacked == beforePreview.Unpacked);
  extract->ResetNetwork();
  CHECK_HR(archive->Extract(&selected, 1, selectionAds ? 1 : 0, 0, NExtract::NPathMode::kNoPaths,
      NExtract::NOverwriteMode::kOverwrite, argv[2], 1, callback));
  CHECK(!extract->Failed);
  CHECK(extract->NetworkMonotonic && extract->NetworkDefined == remote);
  extract->PrintNetwork("test");
  if (cacheOptions.Enabled && remote)
  {
    CAgentFolder *spec = static_cast<CAgentFolder *>((IFolderFolder *)folder);
    printf("ARCHIVE_CACHE %llu %s\n", spec->_agentSpec->RemoteSource.Spec->DiskCacheHits,
        UnicodeStringToMultiByte(spec->_agentSpec->RemoteSource.Spec->DiskCache.Status.c_str(), CP_UTF8).Ptr());
  }
  printf("Agent open/browse/extract/test/read-only checks passed.\n");
  return 0;
}
