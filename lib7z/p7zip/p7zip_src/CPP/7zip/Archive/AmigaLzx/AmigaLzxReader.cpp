// AmigaLzxReader.cpp -- reads the headers of Amiga LZX archives
// 2027-01-01 : Marcin Labenski

#include "StdAfx.h"

#include <time.h>

#include "../../../../C/7zCrc.h"
#include "../../../../C/CpuArch.h"

#include "../../../Windows/TimeUtils.h"

#include "../../Common/StreamUtils.h"

#include "AmigaLzxReader.h"

namespace NArchive {
namespace NAmigaLzx {

/*
A date has the day in the 5 highest bits, then the month from 0 (4 bits), the
year (6), hour (5), minute (6) and second (6). The years are stored as in LZX 1.21
with the year 2000 patch of dr.Titus (LZX_Y2Kfix on Aminet):
  8-29  : 1978-1999
  30-57 : 2006-2033
  58-63 : 2000-2005
  0-7   : 2034-2041
Some archives from 2000-2005 have 30-35 for these years, so their dates are read
as 6 years later. There is no way to recognize them.
*/
bool DateToFileTime(UInt32 date, FILETIME &utc)
{
  const unsigned year = (date >> 17) & 0x3F;
  struct tm t;
  memset(&t, 0, sizeof(t));
  t.tm_mday = date >> 27;
  t.tm_mon = (date >> 23) & 0xF;
  t.tm_year = (year < 8 ? 134 : year < 30 ? 70 : year < 58 ? 76 : 42) + year;
  t.tm_hour = (date >> 12) & 0x1F;
  t.tm_min = (date >> 6) & 0x3F;
  t.tm_sec = date & 0x3F;
  t.tm_isdst = -1;
  if (t.tm_mday == 0 || t.tm_mon > 11 || t.tm_hour > 23 || t.tm_min > 59 || t.tm_sec > 59)
  {
    return false;
  }
  const time_t unixTime = mktime(&t); // the Amiga has local time
  return unixTime != (time_t)-1 && NWindows::NTime::UnixTime64ToFileTime(unixTime, utc);
}

void CArchiveReader::Clear()
{
  Items.Clear();
  Groups.Clear();
  PhySize = 0;
  ErrorFlags = 0;
}

static AString GetString(const Byte *p, unsigned size)
{
  AString s;
  for (unsigned i = 0; i < size && p[i] != 0; i++)
  {
    s += (char)p[i];
  }
  return s;
}

HRESULT CArchiveReader::ReadItem(IInStream *stream, UInt64 pos, CItemEx &item, UInt64 &dataPos, bool &filled)
{
  filled = false;
  Byte buf[kItemHeaderSize + 255 * 2];
  size_t size = kItemHeaderSize;
  RINOK(stream->Seek(pos, STREAM_SEEK_SET, NULL));
  RINOK(ReadStream(stream, buf, &size));
  if (size == 0) return S_OK;
  if (size != kItemHeaderSize)
  {
    ErrorFlags |= kpv_ErrorFlags_UnexpectedEnd;
    return S_OK;
  }
  const unsigned nameSize = buf[kOffs_NameSize];
  const unsigned commentSize = buf[kOffs_CommentSize];
  const size_t rem = nameSize + commentSize;
  size = rem;
  RINOK(ReadStream(stream, buf + kItemHeaderSize, &size));
  if (size != rem)
  {
    ErrorFlags |= kpv_ErrorFlags_UnexpectedEnd;
    return S_OK;
  }
  const UInt32 crc = GetUi32(buf + kOffs_HeaderCrc);
  SetUi32(buf + kOffs_HeaderCrc, 0);
  if (CrcCalc(buf, kItemHeaderSize + rem) != crc)
  {
    ErrorFlags |= kpv_ErrorFlags_HeadersError;
    return S_OK;
  }
  item.Attrib = buf[kOffs_Attrib];
  item.Size = GetUi32(buf + kOffs_Size);
  item.PackSize = GetUi32(buf + kOffs_PackSize);
  item.Machine = buf[kOffs_Machine];
  item.Method = buf[kOffs_Method];
  item.Flags = buf[kOffs_Flags];
  item.Date = GetBe32(buf + kOffs_Date);
  item.Crc = GetUi32(buf + kOffs_DataCrc);
  item.Name = GetString(buf + kItemHeaderSize, nameSize);
  item.Comment = GetString(buf + kItemHeaderSize + nameSize, commentSize);
  dataPos = pos + kItemHeaderSize + rem;
  filled = true;
  return S_OK;
}

HRESULT CArchiveReader::Open(IInStream *stream, IArchiveOpenCallback *callback)
{
  Clear();
  UInt64 fileSize;
  RINOK(stream->Seek(0, STREAM_SEEK_END, &fileSize));
  RINOK(stream->Seek(0, STREAM_SEEK_SET, NULL));
  RINOK(ReadStream_FALSE(stream, ArcHeader, kArcHeaderSize));
  if (memcmp(ArcHeader, "LZX", 3) != 0) return S_FALSE;
  PhySize = kArcHeaderSize;
  if (callback)
  {
    RINOK(callback->SetTotal(NULL, &fileSize));
  }

  bool isOpenGroup = false; // its data was not found yet
  for (;;)
  {
    CItemEx item;
    UInt64 dataPos = 0;
    bool filled;
    RINOK(ReadItem(stream, PhySize, item, dataPos, filled));
    if (!filled) break;

    if (!isOpenGroup)
    {
      CGroup group;
      group.FirstItem = Items.Size();
      group.NumItems = 0;
      group.HeaderPos = PhySize;
      group.Size = 0;
      Groups.Add(group);
    }
    CGroup &group = Groups.Back();
    group.NumItems++;
    group.Size += item.Size;
    group.DataPos = dataPos;
    group.PackSize = item.PackSize;
    group.Method = item.Method;
    // the data comes after the first item that has a packed size
    const bool isEmpty = (item.Size == 0 && (item.Flags & kFlag_Merged) == 0);
    isOpenGroup = (item.PackSize == 0 && (isOpenGroup || !isEmpty));

    item.Group = Groups.Size() - 1;
    Items.Add(item);
    PhySize = group.GetEndPos();
    if (PhySize > fileSize)
    {
      PhySize = fileSize;
      ErrorFlags |= kpv_ErrorFlags_UnexpectedEnd;
      break;
    }
    if (callback && Items.Size() % 100 == 0)
    {
      const UInt64 numFiles = Items.Size();
      RINOK(callback->SetCompleted(&numFiles, &PhySize));
    }
  }
  if (isOpenGroup && Groups.Back().Size != 0)
  {
    ErrorFlags |= kpv_ErrorFlags_UnexpectedEnd;
  }
  // an archive without items is only its header
  return (Items.IsEmpty() && fileSize != kArcHeaderSize) ? S_FALSE : S_OK;
}

}}
