// AmigaLzxReader.h -- reads the headers of Amiga LZX archives
// 2027-01-01 : Marcin Labenski

#ifndef __ARCHIVE_AMIGA_LZX_READER_H
#define __ARCHIVE_AMIGA_LZX_READER_H

#include "../IArchive.h"

#include "AmigaLzx.h"

namespace NArchive {
namespace NAmigaLzx {

struct CItemEx: public CItem
{
  unsigned Group;
};

// Items that share one stream of data. Files that are not merged, folders and
// empty files have groups of their own
struct CGroup
{
  unsigned FirstItem;
  unsigned NumItems;
  UInt64 HeaderPos; // of the first item
  UInt64 DataPos;
  UInt32 PackSize;
  UInt64 Size;
  Byte Method;

  UInt64 GetEndPos() const { return DataPos + PackSize; }
};

class CArchiveReader
{
  HRESULT ReadItem(IInStream *stream, UInt64 pos, CItemEx &item, UInt64 &dataPos, bool &filled);

public:
  CObjectVector<CItemEx> Items;
  CRecordVector<CGroup> Groups;
  Byte ArcHeader[kArcHeaderSize];
  UInt64 PhySize;
  UInt32 ErrorFlags;

  CArchiveReader() { Clear(); }
  void Clear();
  // S_FALSE: not an archive
  HRESULT Open(IInStream *stream, IArchiveOpenCallback *callback);
};

// false: there is no valid date
bool DateToFileTime(UInt32 date, FILETIME &utc);

}}

#endif
