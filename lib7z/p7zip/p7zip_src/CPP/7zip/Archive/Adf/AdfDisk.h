// AdfDisk.h -- the layout of Amiga floppy disks
// Written from the description of the AmigaDOS disk layout - no code was
// copied from other ADF programs.
// 2026-12-28 : Marcin Labenski : Public domain.

#ifndef __ARCHIVE_ADF_DISK_H
#define __ARCHIVE_ADF_DISK_H

#include "../../../Common/MyTypes.h"

namespace NArchive {
namespace NAdf {

/*
An image is a plain copy of all the 512-byte blocks of a disk. Numbers are
big-endian. Block 0 starts with "DOS" and a byte that tells the file system:
  bit 0      : FFS (data blocks hold only data), otherwise OFS
  values 2-3 : the same two with "international" file names
  values 4-5 : the same two with a directory cache, which can be ignored
  values 6-7 : long file names, a different layout that is not supported

The root block is in the middle of the disk. The root, each folder and each
file have a header block, and the sum of all its 32-bit words is 0. A folder
header has a hash table of 72 block numbers; entries that share a slot are
chained. A file header has the numbers of its first 72 data blocks, the last
one first, and extension blocks have those of the following ones.
*/

static const unsigned kBlockSize = 512;

static const UInt32 kNumBlocks_DD = 1760; //  880 KB
static const UInt32 kNumBlocks_HD = 3520; // 1760 KB

static const unsigned kNumSlots = 72;
static const unsigned kOfsHeaderSize = 24;
static const unsigned kNameMax = 30;

// types of blocks
static const UInt32 kType_Header = 2;
static const UInt32 kType_Data = 8;
static const UInt32 kType_Extension = 16;

// kinds of headers
static const Int32 kKind_Root = 1;
static const Int32 kKind_Dir = 2;
static const Int32 kKind_SoftLink = 3;
static const Int32 kKind_DirLink = 4;
static const Int32 kKind_File = -3;
static const Int32 kKind_FileLink = -4;

// offsets in header blocks
static const unsigned kOffs_Type = 0;
static const unsigned kOffs_OwnBlock = 4;
static const unsigned kOffs_NumDataSlots = 8;
static const unsigned kOffs_TableSize = 12;
static const unsigned kOffs_FirstData = 16;
static const unsigned kOffs_Checksum = 20;
static const unsigned kOffs_Table = 24;
static const unsigned kOffs_FirstDataSlot = kOffs_Table + (kNumSlots - 1) * 4;
static const unsigned kOffs_BitmapValid = 312;
static const unsigned kOffs_BitmapBlock = 316;
static const unsigned kOffs_FileSize = 324;
static const unsigned kOffs_Comment = 328;
static const unsigned kOffs_Date = 420;
static const unsigned kOffs_Name = 432;
static const unsigned kOffs_LinkTarget = 468;
static const unsigned kOffs_DiskDate = 472;
static const unsigned kOffs_RootCreated = 484;
static const unsigned kOffs_NextInSlot = 496;
static const unsigned kOffs_Parent = 500;
static const unsigned kOffs_Extension = 504;
static const unsigned kOffs_Kind = 508;

inline unsigned GetDataPerBlock(bool isFfs)
{
  return isFfs ? kBlockSize : kBlockSize - kOfsHeaderSize;
}

}}

#endif
