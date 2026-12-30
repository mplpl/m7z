// AdfDiskWriter.h -- makes new Amiga floppy disks
// Written from the description of the AmigaDOS disk layout - no code was
// copied from other ADF programs.
// 2026-12-28 : Marcin Labenski : Public domain.

#ifndef __ARCHIVE_ADF_DISK_WRITER_H
#define __ARCHIVE_ADF_DISK_WRITER_H

#include "../../../Common/MyBuffer.h"
#include "../../../Common/MyString.h"
#include "../../../Common/MyWindows.h"

#include "AdfDisk.h"

namespace NArchive {
namespace NAdf {

// All names here are as on the disk, in the encoding of the Amiga

// blocks that files and folders can't use:
// the boot blocks, the root and the map of free blocks
static const unsigned kNumReservedBlocks = 4;

// blocks for a file with its headers
UInt64 GetNumFileBlocks(UInt64 size, bool isFfs);

// a file or folder to write
struct CNewItem
{
  AString Name;
  int Parent;     // or -1
  bool IsDir;
  FILETIME Time;
  UInt32 Block;   // for folders
};

// Adds the item and those of its folders that were not added yet.
// The path has '/' between names.
HRESULT AddNewItem(const AString &path, bool isDir, const FILETIME &time,
    UInt32 numItemsMax, CObjectVector<CNewItem> &newItems, int &index);

// A new disk. Blocks are used from the middle on, as they are next to the root.
class CDiskWriter
{
  CByteBuffer _data;
  CByteBuffer _used;
  CRecordVector<UInt32> _headers; // blocks that have a checksum, except the bitmap
  const bool _isFfs;
  const UInt32 _numBlocks;
  const UInt32 _root;
  const UInt32 _bitmap;
  UInt32 _next;
  UInt32 _numFree;

  Byte *GetBlock(UInt32 block) { return (Byte *)_data + (size_t)block * kBlockSize; }
  UInt32 AddBlock();
  void SetChecksum(UInt32 block, unsigned offset);
  void SetHeader(UInt32 block, UInt32 parent, const AString &name, const FILETIME &time, Int32 kind);

public:
  // the name has up to kNameMax characters
  CDiskWriter(bool isFfs, UInt32 numBlocks, const AString &name);
  UInt32 GetRoot() const { return _root; }
  UInt32 GetNumFree() const { return _numFree; }
  UInt32 AddFolder(UInt32 parent, const AString &name, const FILETIME &time);
  void AddFile(UInt32 parent, const AString &name, const FILETIME &time, const Byte *data, size_t size);
  const CByteBuffer &Finish();
};

}}

#endif
