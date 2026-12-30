// AdfDiskReader.cpp -- reads Amiga floppy disks.
// Written from the description of the AmigaDOS disk layout - no code was
// copied from other ADF programs.
// 2026-12-28 : Marcin Labenski : Public domain.

#include "StdAfx.h"

#include "../../../../C/CpuArch.h"

#include "../../../Windows/TimeUtils.h"

#include "../../Common/StreamUtils.h"

#include "AdfDisk.h"
#include "AdfDiskReader.h"

using namespace NWindows;

namespace NArchive {
namespace NAdf {

static const unsigned kCommentMax = 79;

// images may have some extra tracks, but this is only for floppy disks
static const UInt32 kImageSizeMax = 1 << 22;

// AmigaDOS paths have up to 255 characters, so real disks don't reach this
static const unsigned kLevelMax = 128;

static bool IsChecksumOK(const Byte *p)
{
  UInt32 sum = 0;
  for (unsigned i = 0; i < kBlockSize; i += 4) sum += GetBe32(p + i);
  return sum == 0;
}

static bool IsHeader(const Byte *p)
{
  return p && GetBe32(p + kOffs_Type) == kType_Header && IsChecksumOK(p);
}

static Int32 GetKind(const Byte *p) { return (Int32)GetBe32(p + kOffs_Kind); }

// strings have their length in the first byte
static bool GetString(const Byte *p, unsigned maxLen, AString &s)
{
  s.Empty();
  const unsigned len = p[0];
  if (len > maxLen) return false;
  for (unsigned i = 1; i <= len; i++)
  {
      s += (p[i] == 0 ? '_' : (char)p[i]);
  }
  return true;
}

// local time: days since 1978-01-01, minutes, 1/50 seconds
static bool GetDate(const Byte *p, FILETIME &utc)
{
  const UInt32 days = GetBe32(p);
  const UInt32 mins = GetBe32(p + 4);
  const UInt32 ticks = GetBe32(p + 8);
  if ((days | mins | ticks) == 0 || days >= (1 << 17) || mins >= 24 * 60 || ticks >= 60 * 50)
  {
      return false;
  }
  UInt64 t;
  if (!NTime::GetSecondsSince1601(1978, 1, 1, 0, 0, 0, t)) return false;
  t += (UInt64)days * (24 * 60 * 60) + mins * 60;
  t = t * 10000000 + (UInt64)ticks * 200000;
  FILETIME localTime;
  localTime.dwLowDateTime = (DWORD)t;
  localTime.dwHighDateTime = (DWORD)(t >> 32);
  return LocalFileTimeToFileTime(&localTime, &utc) != FALSE;
}

bool CItem::IsDir() const { return Kind == kKind_Dir; }
bool CItem::IsSoftLink() const { return Kind == kKind_SoftLink; }
bool CItem::IsDirLink() const { return Kind == kKind_DirLink; }

void CDiskReader::Clear()
{
  Items.Clear();
  _image.Free();
  PhySize = 0;
  _numBlocks = 0;
  _root = 0;
  IsFfs = false;
  HeadersError = false;
}

// returns NULL for a number that is not a block of files or folders
const Byte *CDiskReader::GetBlock(UInt32 index) const
{
  if (index < 2 || index >= _numBlocks) return NULL;
  return (const Byte *)_image + (size_t)index * kBlockSize;
}

bool CDiskReader::FindRoot()
{
  // images with extra tracks can have the root where a normal disk has it
  const UInt32 standard = (_numBlocks < kNumBlocks_HD ? kNumBlocks_DD : kNumBlocks_HD) / 2;
  const UInt32 places[] = { standard, _numBlocks / 2 };
  for (unsigned i = 0; i < ARRAY_SIZE(places); i++)
  {
    const Byte *p = GetBlock(places[i]);
    if (IsHeader(p) && GetKind(p) == kKind_Root && GetBe32(p + kOffs_TableSize) == kNumSlots)
    {
      _root = places[i];
      return true;
    }
  }
  return false;
}

bool CDiskReader::AddItem(int parent, UInt32 block, const Byte *header)
{
  AString name;
  if (!GetString(header + kOffs_Name, kNameMax, name) || name.IsEmpty())
  {
      return false;
  }

  CItem item;
  item.Header = block;
  item.DataHeader = block;
  item.Parent = parent;
  item.Level = (parent < 0 ? 0 : Items[parent].Level + 1);
  if (item.Level > kLevelMax) return false;
  item.Kind = GetKind(header);

  switch (item.Kind)
  {
    case kKind_Dir:
    case kKind_SoftLink:
    case kKind_DirLink:
      break;
    case kKind_FileLink:
      item.DataHeader = GetBe32(header + kOffs_LinkTarget);
      header = GetBlock(item.DataHeader);
      if (!IsHeader(header) || GetKind(header) != kKind_File)
        return false;
      // fall through
    case kKind_File:
      if (GetBe32(header + kOffs_FileSize) > kImageSizeMax)
        return false;
      break;
    default:
      return false;
  }
  Items.Add(item);
  return true;
}

void CDiskReader::AddFolder(int parent, const Byte *header, CByteBuffer &used)
{
  for (unsigned slot = 0; slot < kNumSlots; slot++)
  {
    UInt32 block = GetBe32(header + kOffs_Table + slot * 4);
    while (block != 0)
    {
      const Byte *p = GetBlock(block);
      // each header belongs to one folder, so this also stops at loops
      if (!IsHeader(p) || used[block])
      {
        HeadersError = true;
        break;
      }
      used[block] = 1;
      if (!AddItem(parent, block, p)) HeadersError = true;
      block = GetBe32(p + kOffs_NextInSlot);
    }
  }
}

HRESULT CDiskReader::Read(IInStream *stream)
{
  UInt64 size;
  RINOK(stream->Seek(0, STREAM_SEEK_END, &size));
  RINOK(stream->Seek(0, STREAM_SEEK_SET, NULL));

  Byte boot[4];
  RINOK(ReadStream_FALSE(stream, boot, sizeof(boot)));
  if (boot[0] != 'D' || boot[1] != 'O' || boot[2] != 'S' || boot[3] > 5) return S_FALSE;
  if (size > kImageSizeMax || size <= (kNumBlocks_DD / 2) * kBlockSize) return S_FALSE;

  RINOK(stream->Seek(0, STREAM_SEEK_SET, NULL));
  _image.Alloc((size_t)size);
  RINOK(ReadStream_FALSE(stream, _image, (size_t)size));
  PhySize = size;
  _numBlocks = (UInt32)(size / kBlockSize);
  IsFfs = ((boot[3] & 1) != 0);

  if (!FindRoot()) return S_FALSE;

  CByteBuffer used(_numBlocks);
  memset(used, 0, _numBlocks);
  used[_root] = 1;
  AddFolder(-1, GetBlock(_root), used);
  for (unsigned i = 0; i < Items.Size(); i++) // grows inside the loop
  {
    if (Items[i].IsDir()) AddFolder((int)i, GetBlock(Items[i].Header), used);
  }
  return S_OK;
}

HRESULT CDiskReader::Open(IInStream *stream)
{
  Clear();
  const HRESULT res = Read(stream);
  if (res != S_OK) Clear();
  return res;
}

bool CDiskReader::GetVolumeName(AString &s) const
{
  const Byte *root = GetBlock(_root);
  return root && GetString(root + kOffs_Name, kNameMax, s);
}

bool CDiskReader::GetVolumeTime(FILETIME &utc) const
{
  const Byte *root = GetBlock(_root);
  return root && GetDate(root + kOffs_Date, utc);
}

bool CDiskReader::GetCreationTime(FILETIME &utc) const
{
  const Byte *root = GetBlock(_root);
  return root && GetDate(root + kOffs_RootCreated, utc);
}

bool CDiskReader::GetTime(const CItem &item, FILETIME &utc) const
{
  return GetDate(GetBlock(item.Header) + kOffs_Date, utc);
}

bool CDiskReader::GetComment(const CItem &item, AString &s) const
{
  return GetString(GetBlock(item.Header) + kOffs_Comment, kCommentMax, s) && !s.IsEmpty();
}

AString CDiskReader::GetName(const CItem &item) const
{
  AString s;
  GetString(GetBlock(item.Header) + kOffs_Name, kNameMax, s);
  return s;
}

AString CDiskReader::GetSoftLinkPath(const CItem &item) const
{
  AString s;
  const Byte *path = GetBlock(item.Header) + kOffs_Table;
  for (unsigned i = 0; i < kNumSlots * 4 && path[i] != 0; i++)
  {
      s += (char)path[i];
  }
  return s;
}

int CDiskReader::FindDirLinkTarget(const CItem &item) const
{
  const UInt32 target = GetBe32(GetBlock(item.Header) + kOffs_LinkTarget);
  FOR_VECTOR (i, Items)
    if (Items[i].Header == target) return (int)i;
  return -1;
}

UInt32 CDiskReader::GetFileSize(const CItem &item) const
{
  return GetBe32(GetBlock(item.DataHeader) + kOffs_FileSize);
}

Int32 CDiskReader::ReadFile(const CItem &item, CByteBuffer &buf, size_t &processed) const
{
  processed = 0;
  const size_t size = GetFileSize(item);
  const size_t dataPerBlock = GetDataPerBlock(IsFfs);
  Int32 res = NExtract::NOperationResult::kOK;
  buf.Alloc(size);
  const Byte *header = GetBlock(item.DataHeader);
  unsigned slot = 0;

  while (processed < size)
  {
    if (slot == kNumSlots)
    {
      const UInt32 next = GetBe32(header + kOffs_Extension);
      header = GetBlock(next);
      if (!header)
      {
          return next < _numBlocks ?
            NExtract::NOperationResult::kDataError :
            NExtract::NOperationResult::kUnexpectedEnd;
      }
      if (GetBe32(header + kOffs_Type) != kType_Extension || !IsChecksumOK(header))
      {
          return NExtract::NOperationResult::kDataError;
      }
      slot = 0;
    }

    const UInt32 block = GetBe32(header + kOffs_FirstDataSlot - slot * 4);
    slot++;
    const Byte *data = GetBlock(block);
    if (!data)
    {
        return block < _numBlocks ?
            NExtract::NOperationResult::kDataError :
            NExtract::NOperationResult::kUnexpectedEnd;
    }
    size_t cur = size - processed;
    if (cur > dataPerBlock) cur = dataPerBlock;
    if (!IsFfs)
    {
      if (GetBe32(data) != kType_Data || GetBe32(data + 12) != cur)
      {
          res = NExtract::NOperationResult::kDataError;
      }
      else if (!IsChecksumOK(data) && res == NExtract::NOperationResult::kOK)
      {
          res = NExtract::NOperationResult::kCRCError;
      }
      data += kOfsHeaderSize;
    }
    memcpy(buf + processed, data, cur);
    processed += cur;
  }
  return res;
}

}}
