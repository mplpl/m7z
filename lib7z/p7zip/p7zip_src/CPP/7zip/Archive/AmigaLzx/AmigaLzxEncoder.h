// AmigaLzxEncoder.h -- packs the data of Amiga LZX archives
// 2027-01-01 : Marcin Labenski

#ifndef __ARCHIVE_AMIGA_LZX_ENCODER_H
#define __ARCHIVE_AMIGA_LZX_ENCODER_H

#include "../../../../C/LzFind.h"

#include "../../../Common/MyBuffer.h"

#include "../../ICoder.h"

#include "AmigaLzx.h"

namespace NArchive {
namespace NAmigaLzx {

// Writes to a buffer, and only remembers that it was too small
class CBitWriter
{
  Byte *_buf;
  size_t _size;
  size_t _pos;
  UInt32 _value;
  unsigned _numBits;
  bool _overflow;
public:
  void Init(Byte *buf, size_t size)
  {
    _buf = buf;
    _size = size;
    _pos = 0;
    _value = 0;
    _numBits = 0;
    _overflow = false;
  }
  void WriteBits(UInt32 value, unsigned numBits); // numBits <= 16
  void Finish();
  size_t GetPos() const { return _pos; }
  bool IsOverflow() const { return _overflow; }
};

template <unsigned kNumSymbols, unsigned kLenMax>
struct CHuffmanCode
{
  UInt32 Freqs[kNumSymbols];
  UInt32 Codes[kNumSymbols];
  Byte Lens[kNumSymbols];

  void Init() { memset(Freqs, 0, sizeof(Freqs)); }
  void Build();
  void Write(CBitWriter &bits, unsigned sym) const { bits.WriteBits(Codes[sym], Lens[sym]); }
};

class CEncoder
{
  // Len = 0: Value is a byte. Otherwise it is a distance, or 0 for the previous one
  struct CToken
  {
    UInt16 Len;
    UInt16 Value;
  };
  struct CMatch
  {
    UInt32 Len;
    UInt32 Distance;
  };

  CMatchFinder _finder;
  CObjArray<CToken> _tokens;
  unsigned _numTokens;
  UInt32 _pairs[kMaxMatch * 2 + 2];

  CHuffmanCode<kNumMainSymbols, kMainLenMax> _main;
  CHuffmanCode<kNumAlignSymbols, kAlignLenMax> _align;
  Byte _prevLens[kNumMainSymbols];
  CBitWriter _bits;

  CEncoder(const CEncoder &);
  void operator=(const CEncoder &);

  CMatch FindMatch(const Byte *data, size_t pos, UInt32 prevDistance);
  void WriteLens(unsigned start, unsigned end);
  void WriteBlock();

public:
  CEncoder();
  ~CEncoder();
  // Packs data to dest, which has the same size. packSize = 0: it doesn't get
  // smaller. The size must be below 2 GB
  HRESULT Encode(const Byte *data, size_t size, Byte *dest, size_t &packSize,
      ICompressProgressInfo *progress);
};

}}

#endif
