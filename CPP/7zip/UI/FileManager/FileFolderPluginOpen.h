// FileFolderPluginOpen.h

#ifndef ZIP7_INC_FILE_FOLDER_PLUGIN_OPEN_H
#define ZIP7_INC_FILE_FOLDER_PLUGIN_OPEN_H

#include "../../../Windows/DLL.h"
#ifdef Z7_HTTP
#include "../../../Windows/HttpDiskCache.h"
#endif

struct CFfpOpen
{
  Z7_CLASS_NO_COPY(CFfpOpen)
public:
  // out:
  bool Encrypted;
  #ifdef Z7_HTTP
  bool SkipHttpETag = false;
  bool ExactHttpReads = false;
  unsigned HttpBlockSize = 256u << 10;
  NWindows::CHttpDiskCacheOptions HttpCacheOptions;
  bool FullHttpDownload = false; // in: the user consented to download the entire archive
  bool HttpRangesUnsupported = false; // out: only a full download can open this URL
  bool HttpFullSizeKnown = false;
  UInt64 HttpFullSize = 0;
  #endif
  UString Password;

  NWindows::NDLL::CLibrary Library;
  CMyComPtr<IFolderFolder> Folder;
  UString ErrorMessage;

  CFfpOpen(): Encrypted (false) {}

  HRESULT OpenFileFolderPlugin(IInStream *inStream,
      const FString &path, const UString &arcFormat, HWND parentWindow);
};


#endif
