// Windows HTTP byte-range transport. No archive dependencies.
#ifndef ZIP7_INC_HTTP_RANGE_SOURCE_H
#define ZIP7_INC_HTTP_RANGE_SOURCE_H

#include <string>
#include <vector>
#include "HttpDiskCache.h"
#include "../Common/MyWindows.h"

namespace NWindows {

enum EHttpOperationStage { kHttpConnecting, kHttpCheckingCache, kHttpReadingHeaders,
    kHttpExtracting, kHttpTesting };

struct CHttpRangeOptions
{
  HANDLE CancelEvent = NULL; // caller-owned, must outlive the source
  bool (*CancelCheck)(void *) = NULL;
  void *CancelContext = NULL; // caller-owned, must outlive the source
  int TimeoutMs = 3000;
  unsigned RequestDeadlineMs = 30000;
  bool SkipETagVerification = false; // explicit per-session opt-in; range/size checks remain mandatory
  bool ExactReads = false; // no block rounding/read-ahead; cache variable-sized parts
  unsigned BlockSize = 256u << 10; // block mode: 32, 64, 128, or 256 KiB
  CHttpDiskCacheOptions DiskCache;
  // Explicit per-open consent: when the server ignores byte ranges, download the
  // entire archive into a temporary file deleted on close. Never set by default.
  bool FullDownload = false;
  void (*Progress)(void *, ULONGLONG, ULONGLONG, ULONGLONG) = NULL;
  void *ProgressContext = NULL; // scoped to the current operation
  void (*OperationStage)(void *, unsigned) = NULL;
};

// Whitespace and invisible direction marks that surround links copied from
// documents, chats and right-to-left text.
inline bool IsHttpUrlPadding(wchar_t c)
{
  return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0xa0 || c == 0x3000
      || c == 0x200b || c == 0x200e || c == 0x200f || c == 0x061c || c == 0xfeff
      || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069);
}

// Normalize a URL typed or pasted by the user, as browsers do: trim padding,
// drop embedded tabs/line breaks and the fragment, UTF-8 percent-encode non-ASCII
// path/query text and convert internationalized host names to Punycode. Existing
// escapes and reserved characters are preserved; a valid ASCII URL is unchanged.
// Returns false for text that cannot form a URL (control characters, invalid
// UTF-16, unconvertible host names). Redirect targets are never normalized.
bool NormalizeHttpUrlInput(const std::wstring &input, std::wstring &url);

class CHttpRangeSource
{
  void *_session = NULL;
  void *_connection = NULL;
  std::wstring _path;
  std::wstring _url;
  std::wstring _etag;
  bool _secure = false;
  bool _ready = false;
  bool _retryable = false;
  unsigned _retryDelayMs = 0;
  CHttpRangeOptions _options;
  HANDLE _file = INVALID_HANDLE_VALUE; // full-download copy; FILE_FLAG_DELETE_ON_CLOSE
  HRESULT ReadLocal(ULONGLONG start, unsigned length, std::vector<unsigned char> &data);
  HRESULT Request(ULONGLONG start, unsigned length, bool probe,
      std::vector<unsigned char> &data);
  HRESULT RequestOnce(ULONGLONG start, unsigned length, bool probe,
      std::vector<unsigned char> &data, DWORD begun, std::wstring &redirect);
  HRESULT SetUrl(const std::wstring &url);
  HRESULT Fail(const char *message, HRESULT result = E_FAIL);
  HRESULT FailNetwork();
  void ReportProgress() const;
  CHttpRangeSource(const CHttpRangeSource &) = delete;
  CHttpRangeSource &operator=(const CHttpRangeSource &) = delete;
public:
  CHttpRangeSource() = default;
  ~CHttpRangeSource();
  ULONGLONG Size = 0;
  ULONGLONG Requests = 0;
  ULONGLONG Downloaded = 0; // body bytes actually read, including rejected bodies
  unsigned Status = 0;
  std::string Error;
  // Set when the server answered the probe with the entire archive (HTTP 200).
  // FullSize is its Content-Length when FullSizeKnown; the UI asks for consent.
  bool RangesUnsupported = false;
  bool FullSizeKnown = false;
  ULONGLONG FullSize = 0;
  bool IsFullDownload() const { return _file != INVALID_HANDLE_VALUE; }
  HRESULT Open(const wchar_t *url, const CHttpRangeOptions &options);
  HRESULT Fetch(ULONGLONG start, unsigned length, std::vector<unsigned char> &data);
  bool IsCancelled() const;
  const std::wstring &ETag() const { return _etag; }
  const std::wstring &FinalUrl() const { return _url; }
  bool SkipsETag() const { return _options.SkipETagVerification; }
  void ReportStage(unsigned stage) const
  { if (_options.OperationStage) _options.OperationStage(_options.ProgressContext, stage); }
  void SetProgress(void (*progress)(void *, ULONGLONG, ULONGLONG, ULONGLONG), void *context)
  {
    _options.Progress = progress;
    _options.ProgressContext = context;
    if (!progress) _options.OperationStage = NULL;
    ReportProgress();
  }
  void SetCancelCheck(bool (*check)(void *), void *context)
  {
    _options.CancelCheck = check;
    _options.CancelContext = context;
  }
};

}
#endif
