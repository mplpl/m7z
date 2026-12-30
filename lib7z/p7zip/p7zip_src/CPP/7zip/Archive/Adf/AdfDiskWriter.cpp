// AdfDiskWriter.cpp -- makes new Amiga floppy disks.
// Written from the description of the AmigaDOS disk layout - no code was
// copied from other ADF programs.
// 2026-12-28 : Marcin Labenski : Public domain.

#include "StdAfx.h"

#include "../../../../C/CpuArch.h"

#include "../../../Windows/TimeUtils.h"

#include "AdfDisk.h"
#include "AdfDiskWriter.h"

using namespace NWindows;

namespace NArchive {
namespace NAdf {

static const unsigned kPathMax = 255;

// a time that the disk can't have is left as 0
static void SetDate(Byte *p, const FILETIME &utc)
{
  FILETIME localTime;
  UInt64 start;
  if (!FileTimeToLocalFileTime(&utc, &localTime)
      || !NTime::GetSecondsSince1601(1978, 1, 1, 0, 0, 0, start))
  {
      return;
  }
  // in units of 1/50 second
  UInt64 t = (((UInt64)localTime.dwHighDateTime << 32) + localTime.dwLowDateTime) / 200000;
  start *= 50;
  if (t < start) return;
  t -= start;
  const UInt32 kTicksInMinute = 60 * 50;
  const UInt64 mins = t / kTicksInMinute;
  SetBe32(p, (UInt32)(mins / (24 * 60)));
  SetBe32(p + 4, (UInt32)(mins % (24 * 60)));
  SetBe32(p + 8, (UInt32)(t % kTicksInMinute));
}

static char UpperCase(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 0x20) : c; }

// AmigaDOS ignores the case of names
static bool AreNamesEqual(const AString &a, const AString &b)
{
  if (a.Len() != b.Len()) return false;
  for (unsigned i = 0; i < a.Len(); i++)
  {
      if (UpperCase(a[i]) != UpperCase(b[i])) return false;
  }
  return true;
}

// the slot of a name in the hash table of its folder
static unsigned GetSlot(const AString &name)
{
  UInt32 hash = name.Len();
  for (unsigned i = 0; i < name.Len(); i++)
  {
      hash = (hash * 13 + (Byte)UpperCase(name[i])) & 0x7FF;
  }
  return hash % kNumSlots;
}

UInt64 GetNumFileBlocks(UInt64 size, bool isFfs)
{
  const unsigned dataPerBlock = GetDataPerBlock(isFfs);
  const UInt64 numData = (size + dataPerBlock - 1) / dataPerBlock;
  return numData + (numData <= kNumSlots ? 1 : (numData + kNumSlots - 1) / kNumSlots);
}

HRESULT AddNewItem(const AString &path, bool isDir, const FILETIME &time,
    UInt32 numItemsMax, CObjectVector<CNewItem> &newItems, int &index)
{
  if (path.Len() > kPathMax) return E_PATH_TO_LONG;

  index = -1;
  for (unsigned pos = 0; pos < path.Len();)
  {
    AString name;
    while (pos < path.Len() && path[pos] != '/') name += path[pos++];
    while (pos < path.Len() && path[pos] == '/') pos++;
    if (name.IsEmpty()) continue;
    if (name.Len() > kNameMax) return E_NAME_TO_LONG;
    const bool isLast = (pos == path.Len());
    const bool isFolder = (!isLast || isDir);

    unsigned i;
    for (i = 0; i < newItems.Size(); i++)
    {
        if (newItems[i].Parent == index && AreNamesEqual(newItems[i].Name, name)) break;
    }
    if (i == newItems.Size())
    {
      if (i == numItemsMax) return ERROR_DISK_FULL;
      CNewItem &item = newItems.AddNew();
      item.Name = name;
      item.Parent = index;
      item.IsDir = isFolder;
      item.Time = time;
      item.Block = 0;
    }
    else
    {
      // a folder can come after its files, but nothing else can come twice,
      // and two folders that differ only in case would be merged
      CNewItem &item = newItems[i];
      if (!isFolder || !item.IsDir || item.Name != name) return ERROR_FILE_EXISTS;
      if (isLast) item.Time = time;
    }
    index = (int)i;
  }
  return index < 0 ? E_INVALIDARG : S_OK;
}

CDiskWriter::CDiskWriter(bool isFfs, UInt32 numBlocks, const AString &name):
    _data(numBlocks * kBlockSize),
    _used(numBlocks),
    _isFfs(isFfs),
    _numBlocks(numBlocks),
    _root(numBlocks / 2),
    _bitmap(numBlocks / 2 + 1),
    _next(numBlocks / 2 + 2),
    _numFree(numBlocks - kNumReservedBlocks)
{
  memset(_data, 0, _data.Size());
  memset(_used, 0, _used.Size());
  _used[0] = _used[1] = _used[_root] = _used[_bitmap] = 1;

  memcpy(_data, "DOS", 3);
  _data[3] = (Byte)(_isFfs ? 1 : 0);

  Byte *root = GetBlock(_root);
  SetBe32(root + kOffs_Type, kType_Header);
  SetBe32(root + kOffs_TableSize, kNumSlots);
  SetBe32(root + kOffs_BitmapValid, 0xFFFFFFFF);
  SetBe32(root + kOffs_BitmapBlock, _bitmap);
  SetBe32(root + kOffs_Kind, (UInt32)kKind_Root);
  root[kOffs_Name] = (Byte)name.Len();
  memcpy(root + kOffs_Name + 1, name.Ptr(), name.Len());
  FILETIME now;
  NTime::GetCurUtcFileTime(now);
  SetDate(root + kOffs_Date, now);
  SetDate(root + kOffs_DiskDate, now);
  SetDate(root + kOffs_RootCreated, now);
  _headers.Add(_root);
}

// The caller checks that there is a free block
UInt32 CDiskWriter::AddBlock()
{
  while (_used[_next])
  {
      if (++_next == _numBlocks) _next = 2;
  }
  _used[_next] = 1;
  _numFree--;
  return _next;
}

void CDiskWriter::SetChecksum(UInt32 block, unsigned offset)
{
  Byte *p = GetBlock(block);
  SetBe32(p + offset, 0);
  UInt32 sum = 0;
  for (unsigned i = 0; i < kBlockSize; i += 4) sum += GetBe32(p + i);
  SetBe32(p + offset, 0 - sum);
}

void CDiskWriter::SetHeader(UInt32 block, UInt32 parent, const AString &name, const FILETIME &time, Int32 kind)
{
  Byte *p = GetBlock(block);
  SetBe32(p + kOffs_Type, kType_Header);
  SetBe32(p + kOffs_OwnBlock, block);
  SetDate(p + kOffs_Date, time);
  p[kOffs_Name] = (Byte)name.Len();
  memcpy(p + kOffs_Name + 1, name.Ptr(), name.Len());
  SetBe32(p + kOffs_Parent, parent);
  SetBe32(p + kOffs_Kind, (UInt32)kind);

  // entries that share a slot are in the order of their blocks
  Byte *link = GetBlock(parent) + kOffs_Table + GetSlot(name) * 4;
  while (GetBe32(link) != 0 && GetBe32(link) < block)
  {
      link = GetBlock(GetBe32(link)) + kOffs_NextInSlot;
  }
  SetBe32(p + kOffs_NextInSlot, GetBe32(link));
  SetBe32(link, block);
  _headers.Add(block);
}

UInt32 CDiskWriter::AddFolder(UInt32 parent, const AString &name, const FILETIME &time)
{
  const UInt32 block = AddBlock();
  SetHeader(block, parent, name, time, kKind_Dir);
  return block;
}

void CDiskWriter::AddFile(UInt32 parent, const AString &name, const FILETIME &time, const Byte *data, size_t size)
{
  const UInt32 file = AddBlock();
  SetHeader(file, parent, name, time, kKind_File);
  SetBe32(GetBlock(file) + kOffs_FileSize, (UInt32)size);

  Byte *header = GetBlock(file);
  Byte *link = header + kOffs_FirstData; // place for the number of the next data block
  const unsigned dataPerBlock = GetDataPerBlock(_isFfs);
  unsigned slot = 0;
  for (UInt32 number = 1; size != 0; number++)
  {
    if (slot == kNumSlots)
    {
      const UInt32 extension = AddBlock();
      SetBe32(header + kOffs_Extension, extension);
      header = GetBlock(extension);
      SetBe32(header + kOffs_Type, kType_Extension);
      SetBe32(header + kOffs_OwnBlock, extension);
      SetBe32(header + kOffs_Parent, file);
      SetBe32(header + kOffs_Kind, (UInt32)kKind_File);
      _headers.Add(extension);
      slot = 0;
    }
    const UInt32 block = AddBlock();
    if (link) SetBe32(link, block);
    SetBe32(header + kOffs_FirstDataSlot - slot * 4, block);
    SetBe32(header + kOffs_NumDataSlots, ++slot);

    const unsigned cur = size < dataPerBlock ? (unsigned)size : dataPerBlock;
    Byte *p = GetBlock(block);
    if (_isFfs)
    {
        link = NULL; // only the first block has its number outside of the table
    }
    else
    {
      SetBe32(p, kType_Data);
      SetBe32(p + 4, file);
      SetBe32(p + 8, number);
      SetBe32(p + 12, cur);
      link = p + 16;
      p += kOfsHeaderSize;
      _headers.Add(block);
    }
    memcpy(p, data, cur);
    data += cur;
    size -= cur;
  }
}

const CByteBuffer &CDiskWriter::Finish()
{
  // one bit for each block after the boot blocks, from the lowest one
  Byte *bitmap = GetBlock(_bitmap);
  for (UInt32 i = 2; i < _numBlocks; i++)
  {
      if (!_used[i])
      {
          Byte *p = bitmap + 4 + (i - 2) / 32 * 4;
          SetBe32(p, GetBe32(p) | (UInt32)1 << ((i - 2) % 32));
      }
  }
  SetChecksum(_bitmap, 0);

  FOR_VECTOR (i, _headers)
    SetChecksum(_headers[i], kOffs_Checksum);
  return _data;
}

}}
