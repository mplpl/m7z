// AdfDiskReader.h -- reads Amiga floppy disks.
// Written from the description of the AmigaDOS disk layout - no code was
// copied from other ADF programs.
// 2026-12-28 : Marcin Labenski : Public domain.

#ifndef __ARCHIVE_ADF_DISK_READER_H
#define __ARCHIVE_ADF_DISK_READER_H

#include "../../../Common/MyBuffer.h"
#include "../../../Common/MyString.h"

#include "../IArchive.h"

namespace NArchive {
namespace NAdf {

// All names here are as on the disk, in the encoding of the Amiga

struct CItem
{
  UInt32 Header;     // block with the name, date and comment
  UInt32 DataHeader; // block with the size and data; differs for hard links
  int Parent;        // index of the folder, or -1
  unsigned Level;
  Int32 Kind;

  bool IsDir() const;
  bool IsSoftLink() const;
  bool IsDirLink() const;
};

// An image of a disk that is read as a whole
class CDiskReader
{
  CByteBuffer _image;
  UInt32 _numBlocks;
  UInt32 _root;

  const Byte *GetBlock(UInt32 index) const;
  bool FindRoot();
  void AddFolder(int parent, const Byte *header, CByteBuffer &used);
  bool AddItem(int parent, UInt32 block, const Byte *header);
  HRESULT Read(IInStream *stream);

public:
  CRecordVector<CItem> Items;
  UInt64 PhySize;
  bool IsFfs;
  bool HeadersError;

  CDiskReader() { Clear(); }
  void Clear();
  // S_FALSE: not a disk that can be read
  HRESULT Open(IInStream *stream);
  bool IsOpen() const { return _numBlocks != 0; }

  // these return false if the disk doesn't have the value
  bool GetVolumeName(AString &s) const;
  bool GetVolumeTime(FILETIME &utc) const;
  bool GetCreationTime(FILETIME &utc) const;
  bool GetTime(const CItem &item, FILETIME &utc) const;
  bool GetComment(const CItem &item, AString &s) const;

  AString GetName(const CItem &item) const;
  AString GetSoftLinkPath(const CItem &item) const;
  // returns the index of the item, or -1
  int FindDirLinkTarget(const CItem &item) const;

  // only for files
  UInt32 GetFileSize(const CItem &item) const;
  // Returns NExtract::NOperationResult. On an error, buf has the data up to it;
  // a wrong checksum doesn't stop reading
  Int32 ReadFile(const CItem &item, CByteBuffer &buf, size_t &processed) const;
};

}}

#endif
