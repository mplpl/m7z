// AmigaLzxHandler.cpp -- archives of the Amiga archiver LZX: 7-Zip's interfaces
// 2027-01-01 : Marcin Labenski

#include "StdAfx.h"

#include "../../../../C/7zCrc.h"

#include "../../../Common/ComTry.h"
#include "../../../Common/StringConvert.h"

#include "../../../Windows/PropVariant.h"

#include "../../Common/LimitedStreams.h"
#include "../../Common/ProgressUtils.h"
#include "../../Common/RegisterArc.h"
#include "../../Common/StreamObjects.h"
#include "../../Common/StreamUtils.h"

#include "../../Compress/CopyCoder.h"

#include "../LhArjOut.h"

#include "AmigaLzxDecoder.h"
#include "AmigaLzxReader.h"
#include "AmigaLzxWriter.h"

using namespace NWindows;

namespace NArchive {
namespace NAmigaLzx {

// Unpacks data that is limited to the packed size
static HRESULT Unpack(CDecoder &decoder, IInStream *stream, const CGroup &group,
    ISequentialOutStream *outStream, UInt64 outSize, ICompressProgressInfo *progress)
{
  CLimitedSequentialInStream *limitedSpec = new CLimitedSequentialInStream;
  CMyComPtr<ISequentialInStream> limited = limitedSpec;
  RINOK(stream->Seek(group.DataPos, STREAM_SEEK_SET, NULL));
  limitedSpec->SetStream(stream);
  limitedSpec->Init(group.PackSize);
  if (group.Method == kMethod_Lzx)
  {
    return decoder.Code(limited, outStream, outSize, progress);
  }
  if (group.Method != kMethod_Store) return E_NOTIMPL;
  NCompress::CCopyCoder *copyCoderSpec = new NCompress::CCopyCoder;
  CMyComPtr<ICompressCoder> copyCoder = copyCoderSpec;
  RINOK(copyCoder->Code(limited, outStream, NULL, &outSize, progress));
  return copyCoderSpec->TotalSize == outSize ? S_OK : S_FALSE;
}

// Divides the data of a group into its files
class CGroupOutStream:
  public ISequentialOutStream,
  public CMyUnknownImp
{
  const CObjectVector<CItemEx> *_items;
  const UInt32 *_indices; // the items to extract; NULL: all
  unsigned _numIndices;
  unsigned _curIndex;     // in _indices
  unsigned _item;         // the current item, or the next one if it is not open
  Int32 _askMode;
  CMyComPtr<IArchiveExtractCallback> _callback;

  bool _isOpen;
  bool _isWanted;         // its result has to be reported
  UInt32 _rem;
  UInt32 _crc;
  CMyComPtr<ISequentialOutStream> _stream;

  HRESULT Open();
  HRESULT CloseItem(Int32 opRes);

public:
  MY_UNKNOWN_IMP1(ISequentialOutStream)
  STDMETHOD(Write)(const void *data, UInt32 size, UInt32 *processedSize);

  void Init(const CObjectVector<CItemEx> *items, unsigned firstItem,
      const UInt32 *indices, unsigned numIndices, Int32 askMode, IArchiveExtractCallback *callback)
  {
    _items = items;
    _indices = indices;
    _numIndices = numIndices;
    _curIndex = 0;
    _item = firstItem;
    _askMode = askMode;
    _callback = callback;
    _isOpen = false;
  }
  // empty files need no data
  HRESULT OpenEmpty();
  // for the items that got no complete data
  HRESULT Finish(Int32 opRes);
};

HRESULT CGroupOutStream::Open()
{
  const CItemEx &item = (*_items)[_item];
  _isOpen = true;
  _isWanted = false;
  _rem = item.Size;
  _crc = CRC_INIT_VAL;
  if (_curIndex >= _numIndices || (_indices && _indices[_curIndex] != _item)) return S_OK;
  _curIndex++;
  RINOK(_callback->GetStream(_item, &_stream, _askMode));
  if (_askMode == NExtract::NAskMode::kExtract && !_stream && !item.IsDir()) return S_OK;
  _isWanted = true;
  return _callback->PrepareOperation(_askMode);
}

HRESULT CGroupOutStream::CloseItem(Int32 opRes)
{
  _stream.Release();
  _isOpen = false;
  _item++;
  return _isWanted ? _callback->SetOperationResult(opRes) : S_OK;
}

HRESULT CGroupOutStream::OpenEmpty()
{
  while (_curIndex < _numIndices && (_isOpen ? _rem : (*_items)[_item].Size) == 0)
  {
    if (!_isOpen)
    {
      RINOK(Open());
    }
    RINOK(CloseItem((*_items)[_item].Size == 0 || CRC_GET_DIGEST(_crc) == (*_items)[_item].Crc ?
        NExtract::NOperationResult::kOK :
        NExtract::NOperationResult::kCRCError));
  }
  return S_OK;
}

STDMETHODIMP CGroupOutStream::Write(const void *data, UInt32 size, UInt32 *processedSize)
{
  if (processedSize) *processedSize = 0;
  while (size != 0)
  {
    if (!_isOpen)
    {
      if (_curIndex >= _numIndices) return E_FAIL; // more data than was asked for
      RINOK(Open());
    }
    UInt32 cur = MyMin(size, _rem);
    if (_stream)
    {
      RINOK(WriteStream(_stream, data, cur));
    }
    _crc = CrcUpdate(_crc, data, cur);
    data = (const Byte *)data + cur;
    size -= cur;
    _rem -= cur;
    if (processedSize) *processedSize += cur;
    if (_rem == 0)
    {
      const bool isOk = (CRC_GET_DIGEST(_crc) == (*_items)[_item].Crc);
      RINOK(CloseItem(isOk ? NExtract::NOperationResult::kOK : NExtract::NOperationResult::kCRCError));
      RINOK(OpenEmpty());
    }
  }
  return S_OK;
}

HRESULT CGroupOutStream::Finish(Int32 opRes)
{
  while (_isOpen || _curIndex < _numIndices)
  {
    if (!_isOpen)
    {
      RINOK(Open());
    }
    const Int32 res = ((*_items)[_item].Size == 0 ? (Int32)NExtract::NOperationResult::kOK : opRes);
    RINOK(CloseItem(res));
  }
  return S_OK;
}

class CHandler:
  public IInArchive,
  public IOutArchive,
  public ISetProperties,
  public CMyUnknownImp
{
  CArchiveReader _arc;
  CMyComPtr<IInStream> _stream;
  iconv_t _convToUtf8;
  iconv_t _convFromUtf8;
  NLhArjOut::CLevel _level;

  void CloseConv();
  UString Decode(const AString &s) const;
  UString GetItemPath(const CItem &item) const;
  HRESULT Encode(const wchar_t *path, bool isDir, AString &res) const;
  HRESULT ReadNewProps(IArchiveUpdateCallback *callback, UInt32 index, CItem &item) const;
  HRESULT CopyGroup(CArchiveWriter &writer, ISequentialOutStream *outStream, const CGroup &group,
      const CRecordVector<int> &newIndices, const CObjectVector<CItem> &newItems, CLocalProgress *lps) const;

public:
  MY_UNKNOWN_IMP3(IInArchive, IOutArchive, ISetProperties)
  INTERFACE_IInArchive(;)
  INTERFACE_IOutArchive(;)
  STDMETHOD(SetProperties)(const wchar_t * const *names, const PROPVARIANT *values, UInt32 numProps);

  CHandler(): _convToUtf8((iconv_t)-1), _convFromUtf8((iconv_t)-1) {}
  ~CHandler() { CloseConv(); }
};

void CHandler::CloseConv()
{
  if (_convToUtf8 != (iconv_t)-1) iconv_close(_convToUtf8);
  if (_convFromUtf8 != (iconv_t)-1) iconv_close(_convFromUtf8);
  _convToUtf8 = _convFromUtf8 = (iconv_t)-1;
}

STDMETHODIMP CHandler::Open(IInStream *stream, const UInt64 *, IArchiveOpenCallback *callback)
{
  COM_TRY_BEGIN
  Close();
  const HRESULT res = _arc.Open(stream, callback);
  if (res != S_OK)
  {
    _arc.Clear();
    return res;
  }
  _stream = stream;
  return S_OK;
  COM_TRY_END
}

STDMETHODIMP CHandler::Close()
{
  _arc.Clear();
  _stream.Release();
  return S_OK;
}

STDMETHODIMP CHandler::SetProperties(const wchar_t * const *names, const PROPVARIANT *values, UInt32 numProps)
{
  COM_TRY_BEGIN
  for (UInt32 i = 0; i < numProps; i++)
  {
    UString name = names[i];
    name.MakeLower_Ascii();
    if (name.IsEqualTo("cps"))
    {
      if (values[i].vt != VT_BSTR) continue;
      const AString codePage = UnicodeStringToMultiByte(values[i].bstrVal);
      CloseConv();
      _convToUtf8 = iconv_open("UTF-8-MAC", codePage);
      _convFromUtf8 = iconv_open(codePage, "UTF-8-MAC");
    }
    else
    {
      if (name.IsEmpty()) return E_INVALIDARG;
      RINOK(_level.SetProperty(name, values[i]));
    }
  }
  return S_OK;
  COM_TRY_END
}

UString CHandler::Decode(const AString &s) const
{
  if (_convToUtf8 != (iconv_t)-1)
  {
    return MultiByteToUnicodeString3(s, _convToUtf8);
  }
  UString u; // the Amiga uses ISO-8859-1, the first 256 codes of Unicode
  for (unsigned i = 0; i < s.Len(); i++)
  {
    u += (wchar_t)(Byte)s[i];
  }
  return u;
}

UString CHandler::GetItemPath(const CItem &item) const
{
  UString path = Decode(item.Name);
  if (!path.IsEmpty() && path.Back() == WCHAR_PATH_SEPARATOR) path.DeleteBack();
  return path;
}

static const Byte kProps[] =
{
  kpidPath,
  kpidIsDir,
  kpidSize,
  kpidPackSize,
  kpidMTime,
  kpidCRC,
  kpidMethod,
  kpidComment,
  kpidBlock
};

static const Byte kArcProps[] =
{
  kpidSolid,
  kpidNumBlocks
};

IMP_IInArchive_Props
IMP_IInArchive_ArcProps

STDMETHODIMP CHandler::GetNumberOfItems(UInt32 *numItems)
{
  *numItems = _arc.Items.Size();
  return S_OK;
}

STDMETHODIMP CHandler::GetArchiveProperty(PROPID propID, PROPVARIANT *value)
{
  COM_TRY_BEGIN
  NCOM::CPropVariant prop;
  switch (propID)
  {
    case kpidPhySize: prop = _arc.PhySize; break;
    case kpidErrorFlags: if (_arc.ErrorFlags != 0) prop = _arc.ErrorFlags; break;
    case kpidSolid: prop = _arc.Groups.Size() < _arc.Items.Size(); break;
    case kpidNumBlocks: prop = (UInt32)_arc.Groups.Size(); break;
  }
  prop.Detach(value);
  return S_OK;
  COM_TRY_END
}

STDMETHODIMP CHandler::GetProperty(UInt32 index, PROPID propID, PROPVARIANT *value)
{
  COM_TRY_BEGIN
  NCOM::CPropVariant prop;
  const CItemEx &item = _arc.Items[index];
  const CGroup &group = _arc.Groups[item.Group];
  switch (propID)
  {
    case kpidPath: prop = GetItemPath(item); break;
    case kpidIsDir: prop = item.IsDir(); break;
    case kpidSize: if (!item.IsDir()) prop = item.Size; break;
    case kpidPackSize:
      // as for other solid archives, the first file has the size of the data
      if (!item.IsDir())
      {
        prop = (index == group.FirstItem ? group.PackSize : (UInt32)0);
      }
      break;
    case kpidMTime:
    {
      FILETIME utc;
      if (DateToFileTime(item.Date, utc)) prop = utc;
      break;
    }
    case kpidCRC: if (!item.IsDir()) prop = item.Crc; break;
    case kpidMethod:
      if (!item.IsDir())
      {
        prop = group.Method == kMethod_Lzx ? "LZX" : group.Method == kMethod_Store ? "Store" : "Unknown";
      }
      break;
    case kpidComment: if (!item.Comment.IsEmpty()) prop = Decode(item.Comment); break;
    case kpidBlock: prop = (UInt32)item.Group; break;
  }
  prop.Detach(value);
  return S_OK;
  COM_TRY_END
}

STDMETHODIMP CHandler::Extract(const UInt32 *indices, UInt32 numItems,
    Int32 testMode, IArchiveExtractCallback *extractCallback)
{
  COM_TRY_BEGIN
  const bool allFilesMode = (numItems == (UInt32)(Int32)-1);
  if (allFilesMode) numItems = _arc.Items.Size();
  if (numItems == 0) return S_OK;
  UInt64 total = 0;
  UInt32 i;
  for (i = 0; i < numItems; i++)
  {
    total += _arc.Items[allFilesMode ? i : indices[i]].Size;
  }
  RINOK(extractCallback->SetTotal(total));

  CLocalProgress *lps = new CLocalProgress;
  CMyComPtr<ICompressProgressInfo> progress = lps;
  lps->Init(extractCallback, false);
  const Int32 askMode = testMode ? NExtract::NAskMode::kTest : NExtract::NAskMode::kExtract;

  CGroupOutStream *outStreamSpec = new CGroupOutStream;
  CMyComPtr<ISequentialOutStream> outStream = outStreamSpec;
  CDecoder decoder;

  for (i = 0; i < numItems;)
  {
    RINOK(lps->SetCur());
    const CGroup &group = _arc.Groups[_arc.Items[allFilesMode ? i : indices[i]].Group];
    const UInt32 first = i;
    UInt64 outSize = 0, wantedSize = 0;
    unsigned item = group.FirstItem;
    // the data up to the last of the items that are needed
    for (; i < numItems; i++)
    {
      const UInt32 index = allFilesMode ? i : indices[i];
      if (index < item || index >= group.FirstItem + group.NumItems) break;
      while (item <= index)
      {
        outSize += _arc.Items[item++].Size;
      }
      wantedSize += _arc.Items[index].Size;
    }
    outStreamSpec->Init(&_arc.Items, group.FirstItem,
        allFilesMode ? NULL : indices + first, i - first, askMode, extractCallback);
    RINOK(outStreamSpec->OpenEmpty());

    HRESULT res = S_OK;
    if (outSize != 0)
    {
      res = Unpack(decoder, _stream, group, outStream, outSize, NULL);
    }
    if (res != S_OK && res != S_FALSE && res != E_NOTIMPL) return res;
    RINOK(outStreamSpec->Finish(res == E_NOTIMPL ?
        NExtract::NOperationResult::kUnsupportedMethod :
        NExtract::NOperationResult::kDataError));
    lps->InSize += group.PackSize;
    lps->OutSize += wantedSize;
  }
  return lps->SetCur();
  COM_TRY_END
}

// A name that can not be stored exactly is an error.
HRESULT CHandler::Encode(const wchar_t *path, bool isDir, AString &res) const
{
  UString name;
  for (; *path != 0; path++)
  {
    const UInt32 c = (UInt32)*path;
    // ':' ends the name of a disk
    if (c > 0xFFFF || c == ':') return E_WRONG_FILE_NAME;
    if (c != WCHAR_PATH_SEPARATOR)
    {
      name += (wchar_t)c;
    }
    else if (!name.IsEmpty())
    {
      name += L'/';
    }
  }
  while (!name.IsEmpty() && name.Back() == L'/')
  {
    name.DeleteBack();
  }
  if (name.IsEmpty()) return E_INVALIDARG;
  // composed form: one code for a letter with its accent
  name = MultiByteToUnicodeString(UnicodeStringToMultiByte(name));

  res.Empty();
  if (_convToUtf8 != (iconv_t)-1 && _convFromUtf8 != (iconv_t)-1)
  {
    if (name.Len() > kNameMax) return E_PATH_TO_LONG;
    res = UnicodeStringToMultiByte3(name, _convFromUtf8);
    if (Decode(res) != name) return E_WRONG_FILE_NAME;
  }
  else
  {
    for (unsigned i = 0; i < name.Len(); i++)
    {
      if ((UInt32)name[i] > 0xFF) return E_WRONG_FILE_NAME;
      res += (char)(Byte)name[i];
    }
  }
  if (isDir) res += '/';
  return res.Len() > kNameMax ? E_PATH_TO_LONG : S_OK;
}

HRESULT CHandler::ReadNewProps(IArchiveUpdateCallback *callback, UInt32 index, CItem &item) const
{
  bool isDir = false;
  {
    NCOM::CPropVariant prop;
    RINOK(callback->GetProperty(index, kpidIsDir, &prop));
    if (prop.vt == VT_BOOL)
    {
      isDir = (prop.boolVal != VARIANT_FALSE);
    }
    else if (prop.vt != VT_EMPTY)
    {
      return E_INVALIDARG;
    }
  }
  {
    NCOM::CPropVariant prop;
    RINOK(callback->GetProperty(index, kpidPath, &prop));
    if (prop.vt != VT_BSTR) return E_INVALIDARG;
    RINOK(Encode(prop.bstrVal, isDir, item.Name));
  }
  NCOM::CPropVariant prop;
  RINOK(callback->GetProperty(index, kpidMTime, &prop));
  FILETIME time = { 0, 0 };
  if (prop.vt == VT_FILETIME)
  {
    time = prop.filetime;
  }
  else if (prop.vt != VT_EMPTY)
  {
    return E_INVALIDARG;
  }
  item.Date = FileTimeToDate(time);
  return S_OK;
}

STDMETHODIMP CHandler::GetFileTimeType(UInt32 *type)
{
  *type = NFileTimeType::kUnix;
  return S_OK;
}

// newIndices: for each item of the archive, its index in newItems, or -1 if it
// is deleted
HRESULT CHandler::CopyGroup(CArchiveWriter &writer, ISequentialOutStream *outStream, const CGroup &group,
    const CRecordVector<int> &newIndices, const CObjectVector<CItem> &newItems, CLocalProgress *lps) const
{
  unsigned numKept = 0;
  unsigned i;
  for (i = 0; i < group.NumItems; i++)
  {
    if (newIndices[group.FirstItem + i] >= 0) numKept++;
  }
  if (numKept == 0) return S_OK;

  if (numKept == group.NumItems) // the data stays as it is
  {
    for (i = 0; i < group.NumItems; i++)
    {
      RINOK(writer.WriteItemHeader(newItems[newIndices[group.FirstItem + i]]));
    }
    CLimitedSequentialInStream *limitedSpec = new CLimitedSequentialInStream;
    CMyComPtr<ISequentialInStream> limited = limitedSpec;
    RINOK(_stream->Seek(group.DataPos, STREAM_SEEK_SET, NULL));
    limitedSpec->SetStream(_stream);
    limitedSpec->Init(group.PackSize);
    NCompress::CCopyCoder *copyCoderSpec = new NCompress::CCopyCoder;
    CMyComPtr<ICompressCoder> copyCoder = copyCoderSpec;
    RINOK(copyCoder->Code(limited, outStream, NULL, NULL, lps));
    return copyCoderSpec->TotalSize == group.PackSize ? S_OK : E_FAIL;
  }

  // Some of the merged files are deleted: pack the others again
  if (group.Size > NLhArjOut::kMaxFileSize) return E_NOTIMPL;
  CDynBufSeqOutStream *bufSpec = new CDynBufSeqOutStream;
  CMyComPtr<ISequentialOutStream> buf = bufSpec;
  if (group.Size != 0)
  {
    CDecoder decoder;
    const HRESULT res = Unpack(decoder, _stream, group, buf, group.Size, NULL);
    if (res == S_FALSE) return E_FAIL; // damaged
    RINOK(res);
  }
  const Byte *data = bufSpec->GetBuffer();
  for (i = 0; i < group.NumItems; i++)
  {
    const CItemEx &item = _arc.Items[group.FirstItem + i];
    const int newIndex = newIndices[group.FirstItem + i];
    if (newIndex >= 0)
    {
      if (item.Size != 0 && CrcCalc(data, item.Size) != item.Crc) return E_FAIL;
      RINOK(writer.AddItem(newItems[newIndex], data, NULL));
    }
    data += item.Size;
  }
  return writer.Flush(NULL);
}

static int CompareNames(const int *a, const int *b, void *param)
{
  const CObjectVector<CItem> &items = *(const CObjectVector<CItem> *)param;
  return strcmp(items[*a].Name, items[*b].Name);
}

// LZX normally stores no folders: they are in the names of the files. Folders
// that have items are left out, as unar makes files of all folder entries and
// then has no place for the items.
static void FindNeededFolders(const CObjectVector<CItem> &items, CRecordVector<bool> &isNeeded)
{
  CRecordVector<int> order;
  FOR_VECTOR (i, items)
  {
    order.Add((int)i);
    isNeeded.Add(true);
  }
  order.Sort(CompareNames, (void *)&items);
  // the items of a folder come right after it
  for (unsigned k = 0; k + 1 < order.Size(); k++)
  {
    const AString &name = items[order[k]].Name;
    if (!name.IsEmpty() && name.Back() == '/' && IsString1PrefixedByString2(items[order[k + 1]].Name, name))
      isNeeded[order[k]] = false;
  }
}

STDMETHODIMP CHandler::UpdateItems(ISequentialOutStream *outStream, UInt32 numItems,
    IArchiveUpdateCallback *callback)
{
  COM_TRY_BEGIN
  if (!callback) return E_FAIL;
  if (_stream && _arc.ErrorFlags != 0) // do not rewrite damaged archives
  {
    return E_NOTIMPL;
  }

  CObjectVector<CItem> items;
  CRecordVector<UInt64> newSizes;
  CRecordVector<bool> isNew;
  CRecordVector<int> newIndices; // of the items of the existing archive
  UInt64 total = 0;
  UInt32 i;
  for (i = 0; i < _arc.Items.Size(); i++)
  {
    newIndices.Add(-1);
  }

  // Check everything before the first byte is written
  for (i = 0; i < numItems; i++)
  {
    Int32 newData, newProps;
    UInt32 indexInArc;
    RINOK(callback->GetUpdateItemInfo(i, &newData, &newProps, &indexInArc));
    CItem item;
    UInt64 size = 0;
    if (!IntToBool(newData))
    {
      if (indexInArc >= _arc.Items.Size() || newIndices[indexInArc] >= 0) return E_INVALIDARG;
      newIndices[indexInArc] = (int)i;
      item = _arc.Items[indexInArc];
      if (IntToBool(newProps))
      {
        const bool wasDir = item.IsDir();
        const UInt32 date = item.Date;
        RINOK(ReadNewProps(callback, i, item));
        if (item.IsDir() != wasDir) return E_INVALIDARG;
        // keep a date that would be stored in another way
        FILETIME oldTime, newTime;
        if (!DateToFileTime(date, oldTime)
            || (DateToFileTime(item.Date, newTime) && CompareFileTime(&oldTime, &newTime) == 0))
        {
          item.Date = date;
        }
      }
      total += item.PackSize;
    }
    else
    {
      if (!IntToBool(newProps)) return E_INVALIDARG;
      RINOK(ReadNewProps(callback, i, item));
      if (!item.IsDir())
      {
        NCOM::CPropVariant prop;
        RINOK(callback->GetProperty(i, kpidSize, &prop));
        if (prop.vt == VT_UI8)
        {
          size = prop.uhVal.QuadPart;
        }
        else if (prop.vt != VT_EMPTY)
        {
          return E_INVALIDARG;
        }
        if (size == (UInt64)(Int64)-1) // unknown size, for example stdin
        {
          size = 0;
        }
        if (size > NLhArjOut::kMaxFileSize) return E_NOTIMPL;
      }
      total += size;
    }
    items.Add(item);
    newSizes.Add(size);
    isNew.Add(IntToBool(newData));
  }
  RINOK(callback->SetTotal(total));
  CRecordVector<bool> isNeeded; // only used for new folders
  FindNeededFolders(items, isNeeded);

  CLocalProgress *lps = new CLocalProgress;
  CMyComPtr<ICompressProgressInfo> progress = lps;
  lps->Init(callback, true);

  CArchiveWriter writer(outStream, _level.Level == 0);
  RINOK(writer.WriteArcHeader(_stream ? _arc.ArcHeader : NULL));

  // Existing items keep their order, so that merged files stay together
  FOR_VECTOR (k, _arc.Groups)
  {
    const CGroup &group = _arc.Groups[k];
    RINOK(lps->SetCur());
    RINOK(CopyGroup(writer, outStream, group, newIndices, items, lps));
    lps->InSize += group.PackSize;
    lps->OutSize += group.PackSize;
  }

  for (i = 0; i < numItems; i++)
  {
    if (!isNew[i]) continue;
    RINOK(lps->SetCur());
    CItem &item = items[i];
    CMyComPtr<ISequentialInStream> fileStream;
    const HRESULT res = callback->GetStream(i, &fileStream);
    if (res != S_FALSE) // S_FALSE: the client could not open this file, skip it
    {
      RINOK(res);
      CByteBuffer data;
      size_t size = 0;
      if (!item.IsDir() && fileStream)
      {
        RINOK(NLhArjOut::ReadAll(fileStream, newSizes[i], data, size));
        fileStream.Release();
      }
      item.Size = (UInt32)size;
      if (!item.IsDir() || isNeeded[i])
      {
        RINOK(writer.AddItem(item, data, progress));
      }
    }
    lps->InSize += newSizes[i];
    RINOK(callback->SetOperationResult(NUpdate::NOperationResult::kOK));
  }
  RINOK(writer.Flush(NULL));
  return lps->SetCur();
  COM_TRY_END
}

static const Byte k_Signature[] = { 'L', 'Z', 'X' };

REGISTER_ARC_IO(
  "LZX", "lzx", 0, 0xA1,
  k_Signature,
  0,
  0,
  NULL)

}}
