// AmigaLzxWriter.cpp -- writes Amiga LZX archives
// 2027-01-01 : Marcin Labenski

#include "StdAfx.h"

#include <time.h>

#include "../../../../C/7zCrc.h"
#include "../../../../C/CpuArch.h"

#include "../../../Windows/TimeUtils.h"

#include "../../Common/StreamUtils.h"

#include "AmigaLzxWriter.h"

namespace NArchive {
namespace NAmigaLzx {

static const size_t kGroupSizeMax = 1 << 18; // unpacked size of merged files

// see DateToFileTime
UInt32 FileTimeToDate(const FILETIME &utc)
{
  const time_t unixTime = (time_t)NWindows::NTime::FileTimeToUnixTime64(utc);
  struct tm t;
  if (!localtime_r(&unixTime, &t) || t.tm_year < 78 || t.tm_year > 141)
  {
    return ((UInt32)1 << 27) | (8 << 17); // 1978-01-01, the first date of the Amiga
  }
  const int year = t.tm_year - (t.tm_year < 100 ? 70 : t.tm_year < 106 ? 42 : t.tm_year < 134 ? 76 : 134);
  return ((UInt32)t.tm_mday << 27)
      | ((UInt32)t.tm_mon << 23)
      | ((UInt32)year << 17)
      | ((UInt32)t.tm_hour << 12)
      | ((UInt32)t.tm_min << 6)
      | (UInt32)MyMin(t.tm_sec, 59);
}

HRESULT CArchiveWriter::WriteArcHeader(const Byte *header)
{
  // the bytes after "LZX" are the same as in archives of LZX 1.21
  static const Byte kNewHeader[kArcHeaderSize] = { 'L', 'Z', 'X', 0, 0x0C, 0, 0x0A, 4, 0, 0 };
  return WriteStream(_stream, header ? header : kNewHeader, kArcHeaderSize);
}

HRESULT CArchiveWriter::WriteItemHeader(const CItem &item)
{
  const unsigned nameSize = item.Name.Len();
  const unsigned commentSize = item.Comment.Len();
  if (nameSize > kNameMax || commentSize > 255) return E_INVALIDARG;
  Byte buf[kItemHeaderSize + 255 * 2];
  const size_t size = kItemHeaderSize + nameSize + commentSize;
  memset(buf, 0, kItemHeaderSize);
  buf[kOffs_Attrib] = item.Attrib;
  SetUi32(buf + kOffs_Size, item.Size);
  SetUi32(buf + kOffs_PackSize, item.PackSize);
  buf[kOffs_Machine] = item.Machine;
  buf[kOffs_Method] = item.Method;
  buf[kOffs_Flags] = item.Flags;
  buf[kOffs_CommentSize] = (Byte)commentSize;
  buf[kOffs_Version] = kVersion;
  SetBe32(buf + kOffs_Date, item.Date);
  SetUi32(buf + kOffs_DataCrc, item.Crc);
  buf[kOffs_NameSize] = (Byte)nameSize;
  memcpy(buf + kItemHeaderSize, item.Name.Ptr(), nameSize);
  memcpy(buf + kItemHeaderSize + nameSize, item.Comment.Ptr(), commentSize);
  const UInt32 crc = CrcCalc(buf, size);
  SetUi32(buf + kOffs_HeaderCrc, crc);
  return WriteStream(_stream, buf, size);
}

HRESULT CArchiveWriter::WriteOne(CItem &item, const Byte *data, ICompressProgressInfo *progress)
{
  CByteBuffer packed;
  size_t packSize = 0;
  if (!_store && item.Size != 0)
  {
    packed.Alloc(item.Size);
    RINOK(_encoder.Encode(data, item.Size, packed, packSize, progress));
  }
  item.Flags = 0;
  item.Method = (packSize != 0 ? kMethod_Lzx : kMethod_Store);
  item.PackSize = (packSize != 0 ? (UInt32)packSize : item.Size);
  RINOK(WriteItemHeader(item));
  return WriteStream(_stream, packSize != 0 ? (const Byte *)packed : data, item.PackSize);
}

HRESULT CArchiveWriter::AddItem(const CItem &item, const Byte *data, ICompressProgressInfo *progress)
{
  if (_dataSize + item.Size > kGroupSizeMax || item.IsDir())
  {
    RINOK(Flush(progress));
  }
  CItem newItem = item;
  newItem.Crc = CrcCalc(data, item.Size);
  // empty files are merged too, as LZX does
  if (_store || item.IsDir() || item.Size > kGroupSizeMax)
  {
    return WriteOne(newItem, data, progress);
  }
  if (_data.Size() == 0) _data.Alloc(kGroupSizeMax);
  if (item.Size != 0) memcpy(_data + _dataSize, data, item.Size);
  _dataSize += item.Size;
  _items.Add(newItem);
  return S_OK;
}

HRESULT CArchiveWriter::Flush(ICompressProgressInfo *progress)
{
  CByteBuffer packed;
  size_t packSize = 0;
  if (_items.Size() > 1)
  {
    packed.Alloc(_dataSize);
    RINOK(_encoder.Encode(_data, _dataSize, packed, packSize, progress));
  }
  size_t pos = 0;
  FOR_VECTOR (i, _items)
  {
    CItem &item = _items[i];
    if (packSize == 0) // one file, or files that don't get smaller together
    {
      RINOK(WriteOne(item, _data + pos, progress));
    }
    else
    {
      item.Flags = kFlag_Merged;
      item.Method = kMethod_Lzx;
      item.PackSize = (i + 1 == _items.Size() ? (UInt32)packSize : 0);
      RINOK(WriteItemHeader(item));
    }
    pos += item.Size;
  }
  _items.Clear();
  _dataSize = 0;
  return packSize == 0 ? S_OK : WriteStream(_stream, packed, packSize);
}

}}
