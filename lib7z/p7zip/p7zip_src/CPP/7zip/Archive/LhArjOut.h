// LhArjOut.h -- shared code to create and update LHA and ARJ archives

#ifndef __LH_ARJ_OUT_H
#define __LH_ARJ_OUT_H

#include "../../../C/LhEnc.h"

#include "../../Common/MyBuffer.h"
#include "../../Common/MyString.h"
#include "../../Common/StringConvert.h"

#include "../../Windows/PropVariant.h"
#include "../../Windows/TimeUtils.h"

#include "../Common/LimitedStreams.h"
#include "../Common/MethodProps.h"
#include "../Common/ProgressUtils.h"
#include "../Common/StreamUtils.h"

#include "../Compress/CopyCoder.h"

#include "IArchive.h"

namespace NArchive {
namespace NLhArjOut {

const UInt32 kDosTime1980 = 0x00210000;
const size_t kMaxFileSize = 0x7FFFFFFF;

struct CHeaderInfo
{
  AString Name;     // '/' separators, no trailing one
  bool IsDir;
  bool Packed;
  UInt32 DosTime;
  UInt32 PackSize;
  UInt32 Size;
  UInt32 Crc;
};

// What differs between the two formats
struct CFormat
{
  const CLhEncParams *Params;
  unsigned MaxNameLen;
  unsigned MaxChar;   // highest character code to store if no encoding was chosen
  iconv_t FromUtf8;   // the encoding chosen with "cps", or -1
  iconv_t ToUtf8;

  CFormat(): FromUtf8((iconv_t)-1), ToUtf8((iconv_t)-1) {}

  virtual UInt32 CalcCrc(const Byte *data, size_t size) const = 0;
  virtual void MakeHeader(const CHeaderInfo &h, CByteBuffer &buf) const = 0;
  // new name and time for an existing item, whose data is copied unchanged
  virtual HRESULT MakeRenamedHeader(UInt32 index, const CHeaderInfo &h, CByteBuffer &buf) const = 0;
  virtual void GetPlace(UInt32 index, UInt64 &headerPos, UInt64 &dataPos, UInt64 &packSize) const = 0;
  virtual ~CFormat() {}
};

struct CUpdateItem
{
  bool NewData;
  bool NewProps;
  UInt32 IndexInArc;
  UInt64 Size;
  CHeaderInfo H;
};

struct CLevel
{
  UInt32 Level;
  CLevel(): Level(5) {}

  // -mx0 stores without compression. Other levels are all the same.
  HRESULT SetProperty(const UString &name, const PROPVARIANT &prop)
  {
    if (name[0] == L'x')
    {
      UInt32 v = 9;
      RINOK(ParsePropToUInt32(name.Ptr(1), prop, v));
      Level = v;
      return S_OK;
    }
    if (name.IsPrefixedBy_Ascii_NoCase("mt"))
      return S_OK;
    // these formats have only the modification time, so there is nothing to do
    if (name.IsEqualTo("tc") || name.IsEqualTo("ta") || name.IsEqualTo("tm"))
      return S_OK;
    if (name.IsEqualTo("he"))
    {
      // encrypted headers do not exist here: fail rather than ignore the request
      bool encrypt = true;
      RINOK(PROPVARIANT_to_bool(prop, encrypt));
      return encrypt ? E_INVALIDARG : S_OK;
    }
    return E_INVALIDARG;
  }
};

// The names in these formats have no character set. If an encoding was chosen
// ("cps"), names are stored in it. Otherwise codes up to MaxChar are stored as
// they are. A name that can not be stored exactly is an error.
static HRESULT ConvertName(const CFormat &f, const wchar_t *s, AString &res)
{
  res.Empty();
  UString name;
  for (; *s != 0; s++)
  {
    UInt32 c = (UInt32)*s;
    if (c == WCHAR_PATH_SEPARATOR)
      c = '/';
    else if (c == '\\' || c > 0x10FFFF)
      return E_WRONG_FILE_NAME;
    if (c == '/' && name.IsEmpty())
      continue;
    if (c > 0xFFFF) // the conversion functions work with UTF-16 units
    {
      c -= 0x10000;
      name += (wchar_t)(0xD800 + (c >> 10));
      c = 0xDC00 + (c & 0x3FF);
    }
    name += (wchar_t)c;
  }
  while (!name.IsEmpty() && name.Back() == L'/')
    name.DeleteBack();
    if (name.IsEmpty()) return E_INVALIDARG;
    if (name.Len() > f.MaxNameLen) return E_NAME_TO_LONG;

  // composed form: one code for a letter with its accent
  name = MultiByteToUnicodeString(UnicodeStringToMultiByte(name));

  if (f.FromUtf8 != (iconv_t)-1 && f.ToUtf8 != (iconv_t)-1)
  {
    res = UnicodeStringToMultiByte3(name, f.FromUtf8);
    if (MultiByteToUnicodeString3(res, f.ToUtf8) != name)
      return E_WRONG_FILE_NAME;
    // Shift_JIS has the yen sign at the code of the backslash, so in a name
    // it would turn into a path separator
    const UString separator = MultiByteToUnicodeString3(AString("\\"), f.ToUtf8);
    if (separator.Len() == 1 && name.Find(separator[0]) >= 0)
      return E_WRONG_FILE_NAME;
  }
  else
  {
    for (unsigned i = 0; i < name.Len(); i++)
    {
      if ((UInt32)name[i] > f.MaxChar)
        return E_WRONG_FILE_NAME;
      res += (char)(Byte)name[i];
    }
  }
  return (res.IsEmpty()) ? E_INVALIDARG : (res.Len() > f.MaxNameLen) ? E_PATH_TO_LONG : S_OK;
}

static HRESULT GetUpdateItem(const CFormat &f, IArchiveUpdateCallback *callback, UInt32 i, CUpdateItem &ui)
{
  Int32 newData, newProps;
  RINOK(callback->GetUpdateItemInfo(i, &newData, &newProps, &ui.IndexInArc));
  ui.NewData = IntToBool(newData);
  ui.NewProps = IntToBool(newProps);
  ui.Size = 0;
  ui.H.IsDir = false;
  ui.H.Packed = false;
  ui.H.DosTime = kDosTime1980;
  ui.H.PackSize = ui.H.Size = ui.H.Crc = 0;

  if (ui.NewData && !ui.NewProps)
    return E_INVALIDARG;
  if (ui.NewProps)
  {
    {
      NWindows::NCOM::CPropVariant prop;
      RINOK(callback->GetProperty(i, kpidIsDir, &prop));
      if (prop.vt == VT_BOOL)
        ui.H.IsDir = (prop.boolVal != VARIANT_FALSE);
      else if (prop.vt != VT_EMPTY)
        return E_INVALIDARG;
    }
    {
      NWindows::NCOM::CPropVariant prop;
      RINOK(callback->GetProperty(i, kpidPath, &prop));
      if (prop.vt != VT_BSTR)
        return E_INVALIDARG;
      RINOK(ConvertName(f, prop.bstrVal, ui.H.Name));
    }
    {
      NWindows::NCOM::CPropVariant prop;
      RINOK(callback->GetProperty(i, kpidMTime, &prop));
      if (prop.vt == VT_FILETIME)
      {
        FILETIME local;
        UInt32 t;
        if (FileTimeToLocalFileTime(&prop.filetime, &local)
            && NWindows::NTime::FileTimeToDosTime(local, t))
          ui.H.DosTime = t;
      }
      else if (prop.vt != VT_EMPTY)
        return E_INVALIDARG;
    }
  }
  if (ui.NewData && !ui.H.IsDir)
  {
    NWindows::NCOM::CPropVariant prop;
    RINOK(callback->GetProperty(i, kpidSize, &prop));
    if (prop.vt == VT_UI8)
      ui.Size = prop.uhVal.QuadPart;
    else if (prop.vt != VT_EMPTY)
      return E_INVALIDARG;
    if (ui.Size == (UInt64)(Int64)-1) // unknown size, for example stdin
      ui.Size = 0;
    if (ui.Size > kMaxFileSize)
      return E_NOTIMPL;
  }
  return S_OK;
}

static HRESULT ReadAll(ISequentialInStream *stream, UInt64 expected, CByteBuffer &buf, size_t &size)
{
  size = 0;
  buf.Alloc((size_t)expected + 1); // one more byte, to notice the end at once
  for (;;)
  {
    size_t processed = buf.Size() - size;
    RINOK(ReadStream(stream, buf + size, &processed));
    size += processed;
    if (size > kMaxFileSize)
      return E_NOTIMPL;
    if (size != buf.Size())
      return S_OK;
    CByteBuffer bigger(size * 2 + (1 << 16));
    memcpy(bigger, buf, size);
    buf.Free();
    buf.Alloc(bigger.Size());
    memcpy(buf, bigger, size);
  }
}

struct CProgressArg
{
  CLocalProgress *Lps;
  HRESULT Res;
};

static int EncodeProgress(void *ctx, size_t inSize, size_t outSize)
{
  CProgressArg *arg = (CProgressArg *)ctx;
  UInt64 in = inSize, out = outSize;
  arg->Res = arg->Lps->SetRatioInfo(&in, &out);
  return arg->Res != S_OK;
}

// Writes all items, but neither an archive header nor an end mark.
static HRESULT WriteItems(const CFormat &f, IInStream *inStream, ISequentialOutStream *outStream,
    UInt32 numArcItems, UInt32 numItems, bool store, IArchiveUpdateCallback *callback)
{
  CObjectVector<CUpdateItem> items;
  UInt64 total = 0;
  UInt32 i;

  // Check everything before the first byte is written.
  for (i = 0; i < numItems; i++)
  {
    CUpdateItem ui;
    RINOK(GetUpdateItem(f, callback, i, ui));
    if (ui.NewData)
      total += ui.Size;
    else
    {
      UInt64 headerPos, dataPos, packSize;
      if (!inStream || ui.IndexInArc >= numArcItems)
        return E_INVALIDARG;
      f.GetPlace(ui.IndexInArc, headerPos, dataPos, packSize);
      total += packSize;
    }
    items.Add(ui);
  }
  RINOK(callback->SetTotal(total));

  CMyComPtr<IArchiveUpdateCallbackFile> opCallback;
  callback->QueryInterface(IID_IArchiveUpdateCallbackFile, (void **)&opCallback);

  CLocalProgress *lps = new CLocalProgress;
  CMyComPtr<ICompressProgressInfo> progress = lps;
  lps->Init(callback, true);

  NCompress::CCopyCoder *copyCoderSpec = new NCompress::CCopyCoder;
  CMyComPtr<ICompressCoder> copyCoder = copyCoderSpec;

  CLimitedSequentialInStream *limitedSpec = new CLimitedSequentialInStream;
  CMyComPtr<ISequentialInStream> limited = limitedSpec;
  limitedSpec->SetStream(inStream);

  CByteBuffer header;

  for (i = 0; i < numItems; i++)
  {
    RINOK(lps->SetCur());
    CUpdateItem &ui = items[i];

    if (!ui.NewData)
    {
      UInt64 headerPos, dataPos, packSize;
      f.GetPlace(ui.IndexInArc, headerPos, dataPos, packSize);
      UInt64 pos = headerPos;
      if (ui.NewProps)
      {
        RINOK(f.MakeRenamedHeader(ui.IndexInArc, ui.H, header));
        RINOK(WriteStream(outStream, header, header.Size()));
        pos = dataPos;
      }
      const UInt64 size = dataPos + packSize - pos;
      if (opCallback)
      {
        RINOK(opCallback->ReportOperation(NEventIndexType::kInArcIndex,
            ui.IndexInArc, NUpdateNotifyOp::kReplicate));
      }
      RINOK(inStream->Seek(pos, STREAM_SEEK_SET, NULL));
      limitedSpec->Init(size);
      RINOK(copyCoder->Code(limited, outStream, NULL, NULL, NULL));
      if (copyCoderSpec->TotalSize != size)
        return E_FAIL;
      lps->InSize += packSize;
      lps->OutSize += packSize;
      continue;
    }

    CMyComPtr<ISequentialInStream> fileStream;
    HRESULT res = callback->GetStream(i, &fileStream);
    if (res != S_FALSE) // S_FALSE: the client could not open this file, skip it
    {
      RINOK(res);
      CByteBuffer data, packed;
      size_t size = 0;
      long packSize = 0;
      if (!ui.H.IsDir && fileStream)
      {
        RINOK(ReadAll(fileStream, ui.Size, data, size));
        fileStream.Release();
      }
      if (size != 0 && !store)
      {
        CProgressArg arg = { lps, S_OK };
        packed.Alloc(size);
        packSize = LhEnc_Encode(f.Params, data, size, packed, EncodeProgress, &arg);
        if (packSize == LHENC_ABORT)
          return arg.Res;
        if (packSize < 0)
          return E_OUTOFMEMORY;
      }
      ui.H.Packed = (packSize != 0);
      ui.H.Size = (UInt32)size;
      ui.H.PackSize = ui.H.Packed ? (UInt32)packSize : (UInt32)size;
      ui.H.Crc = f.CalcCrc(data, size);
      f.MakeHeader(ui.H, header);
      RINOK(WriteStream(outStream, header, header.Size()));
      RINOK(WriteStream(outStream, ui.H.Packed ? (const Byte *)packed : (const Byte *)data, ui.H.PackSize));
      lps->OutSize += ui.H.PackSize;
    }
    lps->InSize += ui.Size;
    RINOK(callback->SetOperationResult(NArchive::NUpdate::NOperationResult::kOK));
  }
  return lps->SetCur();
}

}}

#endif
