// AmigaLzx.h -- the layout of Amiga LZX archives
// This is the format of the Amiga archiver LZX, not Microsoft's LZX (CAB, CHM).
// 2027-01-01 : Marcin Labenski
//
// The format was learned from the LZX unpacker of libxmp (lzx_unpack.c
// by Alice Rowan, MIT license) and from real archives.

#ifndef __ARCHIVE_AMIGA_LZX_H
#define __ARCHIVE_AMIGA_LZX_H

#include "../../../Common/MyString.h"
#include "../../../Common/MyWindows.h"

namespace NArchive {
namespace NAmigaLzx {

/*
The archive starts with a 10-byte header, which begins with "LZX". Then each
item has a header, its name and its comment, followed by packed data. Numbers
are little-endian, except for the date.

Small files are usually merged: several headers follow each other, all but the
last with a packed size of 0, and the data after the last one is a single stream
with the contents of all these files.

Packed data is a series of blocks. Its bits are taken from 16-bit big-endian
words, the lowest bit first:
  3 bits      : type: 1 = codes of the previous block, 2 = new codes,
                      3 = new codes, and a code for the low 3 bits of distances
  8 * 3 bits  : only for type 3: lengths of that code
  24 bits     : unpacked size, as 3 bytes, the highest one first
  main code   : for types 2 and 3: lengths of its 768 symbols
  symbols     : 0-255 is a byte. Others are matches: 256 + 32 * L + D, where L is
                the slot of the length - 3, and D is the slot of the distance.
                Extra bits of the distance follow, and then those of the length.
Distance 0 means the previous distance.

The lengths of the main code are stored in two parts, the first 256 and the other
512. Each part starts with 20 lengths of 4 bits, for a code with these symbols:
  0-16 : the length in the previous block minus this one, modulo 17
  17   : a short run of zeros
  18   : a long run of zeros
  19   : a run of one length, whose symbol 0-16 follows
*/

static const unsigned kArcHeaderSize = 10;
static const unsigned kItemHeaderSize = 31;
static const unsigned kNameMax = 255;

// offsets in the header of an item
static const unsigned kOffs_Attrib = 0;
static const unsigned kOffs_Size = 2;
static const unsigned kOffs_PackSize = 6;
static const unsigned kOffs_Machine = 10;
static const unsigned kOffs_Method = 11;
static const unsigned kOffs_Flags = 12;
static const unsigned kOffs_CommentSize = 14;
static const unsigned kOffs_Version = 15;
static const unsigned kOffs_Date = 18;
static const unsigned kOffs_DataCrc = 22;
static const unsigned kOffs_HeaderCrc = 26; // calculated with 0 in this field
static const unsigned kOffs_NameSize = 30;

static const Byte kMethod_Store = 0;
static const Byte kMethod_Lzx = 2;

static const Byte kFlag_Merged = 1;

static const Byte kMachine_Amiga = 10;
static const Byte kVersion = 10;
static const Byte kAttrib_Default = 0x0F; // can be read, written, deleted and executed

// compression
static const Byte kBlock_SameCodes = 1;
static const Byte kBlock_Verbatim = 2;
static const Byte kBlock_Aligned = 3;

static const UInt32 kWindowSize = (UInt32)1 << 16;
static const unsigned kMinMatch = 3;
static const unsigned kMaxMatch = 258;

static const unsigned kNumLiterals = 256;
static const unsigned kNumSlots = 32;
static const unsigned kNumLenSlots = 16;
static const unsigned kNumMainSymbols = kNumLiterals + kNumLenSlots * kNumSlots;
static const unsigned kMainLenMax = 16;

static const unsigned kNumAlignBits = 3;
static const unsigned kNumAlignSymbols = 1 << kNumAlignBits;
static const unsigned kNumAlignLenBits = 3;
static const unsigned kAlignLenMax = 7;

static const unsigned kNumLevelSymbols = 20;
static const unsigned kNumLevelLenBits = 4;
static const unsigned kLevelLenMax = 15;

static const unsigned kLevel_ShortZeros = 17;
static const unsigned kLevel_LongZeros = 18;
static const unsigned kLevel_Same = 19;

// The runs differ between the two parts of the main code
struct CRunParams
{
  unsigned ShortMin; // 4 extra bits
  unsigned LongMin;
  unsigned LongBits;
  unsigned SameMin;  // 1 extra bit

  CRunParams(bool isMatchPart):
      ShortMin(isMatchPart ? 3 : 4),
      LongMin(isMatchPart ? 19 : 20),
      LongBits(isMatchPart ? 6 : 5),
      SameMin(isMatchPart ? 3 : 4)
    {}
};

// Slots are 0, 1, 2, 3, 4-5, 6-7, 8-11, 12-15, 16-23 and so on
inline unsigned GetSlotBits(unsigned slot) { return slot < 4 ? 0 : slot / 2 - 1; }
inline UInt32 GetSlotBase(unsigned slot) { return slot < 4 ? slot : (UInt32)(2 + (slot & 1)) << (slot / 2 - 1); }

struct CItem
{
  AString Name;    // both are in the encoding of the Amiga
  AString Comment;
  UInt32 Size;
  UInt32 PackSize;
  UInt32 Date;
  UInt32 Crc;
  Byte Attrib;
  Byte Machine;
  Byte Method;
  Byte Flags;

  CItem():
      Size(0), PackSize(0), Date(0), Crc(0),
      Attrib(kAttrib_Default), Machine(kMachine_Amiga), Method(kMethod_Store), Flags(0)
    {}
  bool IsDir() const { return Size == 0 && !Name.IsEmpty() && Name.Back() == '/'; }
};

}}

#endif
