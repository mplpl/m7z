// AdfHandler.cpp -- Amiga floppy disk images (ADF): reads them and makes new ones
// 2026-12-28 : Marcin Labenski : Public domain.

#include "StdAfx.h"

#include <iconv.h>

#include "../../../Common/ComTry.h"
#include "../../../Common/StringConvert.h"

#include "../../../Windows/PropVariant.h"

#include "../../Common/MethodProps.h"
#include "../../Common/ProgressUtils.h"
#include "../../Common/RegisterArc.h"
#include "../../Common/StreamObjects.h"
#include "../../Common/StreamUtils.h"

#include "AdfDisk.h"
#include "AdfDiskReader.h"
#include "AdfDiskWriter.h"

using namespace NWindows;

namespace NArchive {
namespace NAdf {

/*
New images are 880 KB disks with OFS, which every Amiga can read, unless other
kinds are chosen with -mfs=[ofs|ffs] and -mformat=[dd|hd]. Their name
is "Untitled", or the one from -mname=[name]. They are not bootable. An existing image is never changed: that would move its files, and
some disks have programs that read blocks at fixed places.
*/

// a link that cannot be followed is shown as a file with the target's path
static bool IsLinkText(const CItem &item)
{
  return item.IsSoftLink() || item.IsDirLink();
}

class CHandler:
  public IInArchive,
  public IInArchiveGetStream,
  public IOutArchive,
  public ISetProperties,
  public CMyUnknownImp
{
  CDiskReader _disk;
  iconv_t _convToUtf8;
  iconv_t _convFromUtf8;

  // the kind of new images
  bool _newIsFfs;
  UInt32 _newNumBlocks;
  UString _newName;

  void CloseConv();
  UString Decode(const AString &s) const;
  UString GetItemName(const CItem &item) const;
  UString GetItemPath(const CItem &item) const;
  AString GetLinkText(const CItem &item) const;
  UInt32 GetSize(const CItem &item) const;
  Int32 ReadData(const CItem &item, CByteBuffer &buf, size_t &processed) const;
  HRESULT Encode(const wchar_t *path, AString &res) const;
  HRESULT EncodeNewName(AString &res) const;

public:
  MY_UNKNOWN_IMP4(IInArchive, IInArchiveGetStream, IOutArchive, ISetProperties)
  INTERFACE_IInArchive(;)
  INTERFACE_IOutArchive(;)
  STDMETHOD(GetStream)(UInt32 index, ISequentialInStream **stream);
  STDMETHOD(SetProperties)(const wchar_t * const *names, const PROPVARIANT *values, UInt32 numProps);

  CHandler():
      _convToUtf8((iconv_t)-1),
      _convFromUtf8((iconv_t)-1),
      _newIsFfs(false),
      _newNumBlocks(kNumBlocks_DD),
      _newName(L"Untitled")
    {}
  ~CHandler() { CloseConv(); }
};

void CHandler::CloseConv()
{
  if (_convToUtf8 != (iconv_t)-1)
    iconv_close(_convToUtf8);
  if (_convFromUtf8 != (iconv_t)-1)
    iconv_close(_convFromUtf8);
  _convToUtf8 = _convFromUtf8 = (iconv_t)-1;
}

STDMETHODIMP CHandler::Open(IInStream *stream, const UInt64 *, IArchiveOpenCallback *)
{
  COM_TRY_BEGIN
  return _disk.Open(stream);
  COM_TRY_END
}

STDMETHODIMP CHandler::Close()
{
  _disk.Clear();
  return S_OK;
}

// one of two words
static HRESULT ParseChoice(const PROPVARIANT &prop, const char *no, const char *yes, bool &res)
{
  if (prop.vt != VT_BSTR)
    return E_INVALIDARG;
  const UString s = prop.bstrVal;
  res = s.IsEqualTo_Ascii_NoCase(yes);
  return (res || s.IsEqualTo_Ascii_NoCase(no)) ? S_OK : E_INVALIDARG;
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
      if (values[i].vt != VT_BSTR)
        continue;
      const AString codePage = UnicodeStringToMultiByte(values[i].bstrVal);
      CloseConv();
      _convToUtf8 = iconv_open("UTF-8-MAC", codePage);
      _convFromUtf8 = iconv_open(codePage, "UTF-8-MAC");
    }
    else if (name.IsEqualTo("he"))
    {
      // encrypted headers do not exist here: fail rather than ignore the request
      bool encrypt = true;
      RINOK(PROPVARIANT_to_bool(values[i], encrypt));
      if (encrypt)
        return E_INVALIDARG;
    }
    else if (name.IsEqualTo("fs"))
    {
      RINOK(ParseChoice(values[i], "ofs", "ffs", _newIsFfs));
    }
    else if (name.IsEqualTo("format"))
    {
      bool isHd;
      RINOK(ParseChoice(values[i], "dd", "hd", isHd));
      _newNumBlocks = isHd ? kNumBlocks_HD : kNumBlocks_DD;
    }
    else if (name.IsEqualTo("name"))
    {
      // it is encoded later, as the encoding can be set after it
      if (values[i].vt != VT_BSTR || values[i].bstrVal[0] == 0)
        return E_INVALIDARG;
      _newName = values[i].bstrVal;
    }
    // general options that make no difference here: there is no compression,
    // and only the modification time is stored
    else if (name[0] != 'x'
        && !name.IsPrefixedBy_Ascii_NoCase("mt")
        && !name.IsEqualTo("tc") && !name.IsEqualTo("ta") && !name.IsEqualTo("tm"))
      return E_INVALIDARG;
  }
  return S_OK;
  COM_TRY_END
}

UString CHandler::Decode(const AString &s) const
{
  if (_convToUtf8 != (iconv_t)-1)
    return MultiByteToUnicodeString3(s, _convToUtf8);
  UString u; // the Amiga uses ISO-8859-1, the first 256 codes of Unicode
  for (unsigned i = 0; i < s.Len(); i++)
    u += (wchar_t)(Byte)s[i];
  return u;
}

UString CHandler::GetItemName(const CItem &item) const
{
  UString name = Decode(_disk.GetName(item));
  // AmigaDOS does not allow this character in names
  name.Replace(WCHAR_PATH_SEPARATOR, L'_');
  // these are ordinary names on the Amiga, but not here
  if (name.IsEqualTo(".") || name.IsEqualTo(".."))
    name.InsertAtFront(L'_');
  return name;
}

UString CHandler::GetItemPath(const CItem &item) const
{
  UString path = GetItemName(item);
  for (int parent = item.Parent; parent >= 0; parent = _disk.Items[parent].Parent)
    path = GetItemName(_disk.Items[parent]) + WCHAR_PATH_SEPARATOR + path;
  return path;
}

AString CHandler::GetLinkText(const CItem &item) const
{
  UString path;
  if (item.IsSoftLink())
    path = Decode(_disk.GetSoftLinkPath(item));
  else
  {
    const int target = _disk.FindDirLinkTarget(item);
    if (target >= 0)
      path = GetItemPath(_disk.Items[target]);
  }
  return UnicodeStringToMultiByte(path, CP_UTF8);
}

UInt32 CHandler::GetSize(const CItem &item) const
{
  return IsLinkText(item) ? GetLinkText(item).Len() : _disk.GetFileSize(item);
}

Int32 CHandler::ReadData(const CItem &item, CByteBuffer &buf, size_t &processed) const
{
  if (!IsLinkText(item))
    return _disk.ReadFile(item, buf, processed);
  const AString s = GetLinkText(item);
  processed = s.Len();
  buf.CopyFrom((const Byte *)(const char *)s, processed);
  return NExtract::NOperationResult::kOK;
}

STDMETHODIMP CHandler::GetStream(UInt32 index, ISequentialInStream **stream)
{
  COM_TRY_BEGIN
  *stream = NULL;
  const CItem &item = _disk.Items[index];
  if (item.IsDir())
    return S_FALSE;
  CByteBuffer buf;
  size_t processed;
  if (ReadData(item, buf, processed) != NExtract::NOperationResult::kOK)
    return S_FALSE;
  Create_BufInStream_WithNewBuffer(buf, processed, stream);
  return S_OK;
  COM_TRY_END
}

static const Byte kProps[] =
{
  kpidPath,
  kpidIsDir,
  kpidSize,
  kpidPackSize,
  kpidMTime,
  kpidComment
};

static const Byte kArcProps[] =
{
  kpidFileSystem,
  kpidVolumeName,
  kpidMTime,
  kpidCTime
};

IMP_IInArchive_Props
IMP_IInArchive_ArcProps

STDMETHODIMP CHandler::GetNumberOfItems(UInt32 *numItems)
{
  *numItems = _disk.Items.Size();
  return S_OK;
}

STDMETHODIMP CHandler::GetArchiveProperty(PROPID propID, PROPVARIANT *value)
{
  COM_TRY_BEGIN
  NCOM::CPropVariant prop;
  FILETIME time;
  switch (propID)
  {
    case kpidPhySize: prop = _disk.PhySize; break;
    case kpidErrorFlags: if (_disk.HeadersError) prop = (UInt32)kpv_ErrorFlags_HeadersError; break;
    case kpidFileSystem: if (_disk.IsOpen()) prop = _disk.IsFfs ? "FFS" : "OFS"; break;
    case kpidMTime: if (_disk.GetVolumeTime(time)) prop = time; break;
    case kpidCTime: if (_disk.GetCreationTime(time)) prop = time; break;
    case kpidVolumeName:
    {
      AString s;
      if (_disk.GetVolumeName(s))
        prop = Decode(s);
      break;
    }
  }
  prop.Detach(value);
  return S_OK;
  COM_TRY_END
}

STDMETHODIMP CHandler::GetProperty(UInt32 index, PROPID propID, PROPVARIANT *value)
{
  COM_TRY_BEGIN
  NCOM::CPropVariant prop;
  FILETIME time;
  const CItem &item = _disk.Items[index];
  switch (propID)
  {
    case kpidPath: prop = GetItemPath(item); break;
    case kpidIsDir: prop = item.IsDir(); break;
    case kpidSize: if (!item.IsDir()) prop = GetSize(item); break;
    case kpidPackSize:
      if (!item.IsDir())
      {
        const UInt32 dataPerBlock = GetDataPerBlock(_disk.IsFfs);
        prop = IsLinkText(item) ? (UInt32)0 :
            (GetSize(item) + dataPerBlock - 1) / dataPerBlock * kBlockSize;
      }
      break;
    case kpidMTime: if (_disk.GetTime(item, time)) prop = time; break;
    case kpidComment:
    {
      AString s;
      if (_disk.GetComment(item, s))
        prop = Decode(s);
      break;
    }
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
  if (allFilesMode)
    numItems = _disk.Items.Size();
  if (numItems == 0)
    return S_OK;

  UInt64 total = 0;
  UInt32 i;
  for (i = 0; i < numItems; i++)
  {
    const CItem &item = _disk.Items[allFilesMode ? i : indices[i]];
    if (!item.IsDir())
      total += GetSize(item);
  }
  RINOK(extractCallback->SetTotal(total));

  CLocalProgress *lps = new CLocalProgress;
  CMyComPtr<ICompressProgressInfo> progress = lps;
  lps->Init(extractCallback, false);
  lps->InSize = lps->OutSize = 0;

  for (i = 0; i < numItems; i++)
  {
    RINOK(lps->SetCur());
    const UInt32 index = allFilesMode ? i : indices[i];
    const CItem &item = _disk.Items[index];
    const Int32 askMode = testMode ?
        NExtract::NAskMode::kTest :
        NExtract::NAskMode::kExtract;
    CMyComPtr<ISequentialOutStream> outStream;
    RINOK(extractCallback->GetStream(index, &outStream, askMode));

    if (item.IsDir())
    {
      RINOK(extractCallback->PrepareOperation(askMode));
      RINOK(extractCallback->SetOperationResult(NExtract::NOperationResult::kOK));
      continue;
    }

    lps->InSize += GetSize(item);
    lps->OutSize = lps->InSize;
    if (!testMode && !outStream)
      continue;
    RINOK(extractCallback->PrepareOperation(askMode));

    CByteBuffer buf;
    size_t processed;
    const Int32 res = ReadData(item, buf, processed);
    if (outStream)
    {
      RINOK(WriteStream(outStream, buf, processed));
    }
    outStream.Release();
    RINOK(extractCallback->SetOperationResult(res));
  }
  return S_OK;
  COM_TRY_END
}

// A name that can not be stored exactly is an error.
HRESULT CHandler::Encode(const wchar_t *path, AString &res) const
{
  UString name;
  for (; *path != 0; path++)
  {
    const UInt32 c = (UInt32)*path;
    if (c > 0xFFFF)
      return E_WRONG_FILE_NAME;
    // ':' ends the name of a disk
    if (c == ':')
      return E_WRONG_FILE_NAME;
    name += (c == WCHAR_PATH_SEPARATOR ? L'/' : (wchar_t)c);
  }
  // composed form: one code for a letter with its accent
  name = MultiByteToUnicodeString(UnicodeStringToMultiByte(name));

  res.Empty();
  if (_convToUtf8 != (iconv_t)-1 && _convFromUtf8 != (iconv_t)-1)
  {
    res = UnicodeStringToMultiByte3(name, _convFromUtf8);
    return Decode(res) == name ? S_OK : E_WRONG_FILE_NAME;
  }
  for (unsigned i = 0; i < name.Len(); i++)
  {
    if ((UInt32)name[i] > 0xFF)
      return E_WRONG_FILE_NAME;
    res += (char)(Byte)name[i];
  }
  return S_OK;
}

HRESULT CHandler::EncodeNewName(AString &res) const
{
  RINOK(Encode(_newName, res));
  if (res.Find('/') >= 0)
    return E_WRONG_FILE_NAME;
  return res.Len() > kNameMax ? E_NAME_TO_LONG : S_OK;
}

STDMETHODIMP CHandler::GetFileTimeType(UInt32 *type)
{
  *type = NFileTimeType::kUnix;
  return S_OK;
}

STDMETHODIMP CHandler::UpdateItems(ISequentialOutStream *outStream, UInt32 numItems,
    IArchiveUpdateCallback *callback)
{
  COM_TRY_BEGIN
  if (_disk.IsOpen()) // an existing image
    return E_NOTIMPL;

  AString diskName;
  RINOK(EncodeNewName(diskName));

  CObjectVector<CNewItem> newItems;
  CRecordVector<int> indices;
  UInt64 total = 0;
  UInt64 numBlocks = 0;
  const UInt32 numFreeBlocks = _newNumBlocks - kNumReservedBlocks;
  UInt32 i;

  // Check everything before any file is read
  for (i = 0; i < numItems; i++)
  {
    Int32 newData, newProps;
    UInt32 indexInArc;
    RINOK(callback->GetUpdateItemInfo(i, &newData, &newProps, &indexInArc));
    if (!IntToBool(newData) || !IntToBool(newProps))
      return E_INVALIDARG;

    bool isDir = false;
    {
      NCOM::CPropVariant prop;
      RINOK(callback->GetProperty(i, kpidIsDir, &prop));
      if (prop.vt == VT_BOOL)
        isDir = (prop.boolVal != VARIANT_FALSE);
      else if (prop.vt != VT_EMPTY)
        return E_INVALIDARG;
    }
    FILETIME time = { 0, 0 };
    {
      NCOM::CPropVariant prop;
      RINOK(callback->GetProperty(i, kpidMTime, &prop));
      if (prop.vt == VT_FILETIME)
        time = prop.filetime;
      else if (prop.vt != VT_EMPTY)
        return E_INVALIDARG;
    }
    if (!isDir)
    {
      NCOM::CPropVariant prop;
      RINOK(callback->GetProperty(i, kpidSize, &prop));
      if (prop.vt == VT_UI8)
      {
        const UInt64 size = prop.uhVal.QuadPart;
        if (size != (UInt64)(Int64)-1) // unknown size, for example stdin
        {
          if (size > _newNumBlocks * kBlockSize)
            return ERROR_DISK_FULL;
          total += size;
          numBlocks += GetNumFileBlocks(size, _newIsFfs) - 1; // the header is counted below
        }
      }
      else if (prop.vt != VT_EMPTY)
        return E_INVALIDARG;
    }
    NCOM::CPropVariant prop;
    RINOK(callback->GetProperty(i, kpidPath, &prop));
    if (prop.vt != VT_BSTR)
      return E_INVALIDARG;
    AString path;
    RINOK(Encode(prop.bstrVal, path));
    int index;
    RINOK(AddNewItem(path, isDir, time, numFreeBlocks, newItems, index));
    indices.Add(index);
  }
  if (numBlocks + newItems.Size() > numFreeBlocks)
    return ERROR_DISK_FULL;
  RINOK(callback->SetTotal(total));

  CDiskWriter disk(_newIsFfs, _newNumBlocks, diskName);
  FOR_VECTOR (k, newItems) // a folder is always before its items
  {
    CNewItem &item = newItems[k];
    if (item.IsDir)
      item.Block = disk.AddFolder(item.Parent < 0 ? disk.GetRoot() : newItems[item.Parent].Block,
          item.Name, item.Time);
  }

  CByteBuffer buf(_newNumBlocks * kBlockSize);
  UInt64 completed = 0;
  for (i = 0; i < numItems; i++)
  {
    RINOK(callback->SetCompleted(&completed));
    const CNewItem &item = newItems[indices[i]];
    CMyComPtr<ISequentialInStream> stream;
    const HRESULT res = callback->GetStream(i, &stream);
    if (res != S_FALSE) // S_FALSE: the client could not open this file, skip it
    {
      RINOK(res);
      if (!item.IsDir)
      {
        size_t size = 0;
        if (stream)
        {
          size = buf.Size();
          RINOK(ReadStream(stream, buf, &size));
          stream.Release();
        }
        // the file can be bigger than it was
        if (GetNumFileBlocks(size, _newIsFfs) > disk.GetNumFree())
          return ERROR_DISK_FULL;
        disk.AddFile(item.Parent < 0 ? disk.GetRoot() : newItems[item.Parent].Block,
            item.Name, item.Time, buf, size);
        completed += size;
      }
    }
    RINOK(callback->SetOperationResult(NUpdate::NOperationResult::kOK));
  }
  const CByteBuffer &data = disk.Finish();
  return WriteStream(outStream, data, data.Size());
  COM_TRY_END
}

static const Byte k_Signature[] = { 'D', 'O', 'S' };

REGISTER_ARC_IO(
  "ADF", "adf", 0, 0xA0,
  k_Signature,
  0,
  0,
  NULL)

}}
