// AmigaLzxEncoder.cpp -- packs the data of Amiga LZX archives
// Matches and Huffman codes come from 7-Zip's own LzFind.c and HuffEnc.c.
// 2027-01-01 : Marcin Labenski

#include "StdAfx.h"

#include "../../../../C/Alloc.h"
#include "../../../../C/HuffEnc.h"

#include "AmigaLzxEncoder.h"

namespace NArchive {
namespace NAmigaLzx {

static const unsigned kNumTokensMax = 1 << 15; // in a block
static const UInt32 kDistanceMax = kWindowSize - 1 - kMaxMatch;
static const UInt32 kCutValue = 64; // how many positions the match finder tries

void CBitWriter::WriteBits(UInt32 value, unsigned numBits)
{
  _value |= value << _numBits;
  _numBits += numBits;
  if (_numBits < 16) return;
  if (_size - _pos < 2)
  {
    _overflow = true;
  }
  else
  {
    _buf[_pos++] = (Byte)(_value >> 8);
    _buf[_pos++] = (Byte)_value;
  }
  _value >>= 16;
  _numBits -= 16;
}

void CBitWriter::Finish()
{
  if (_numBits != 0) WriteBits(0, 16 - _numBits);
  // Some programs read a little after the last code, so add an unused word
  WriteBits(0, 16);
}

template <unsigned kNumSymbols, unsigned kLenMax>
void CHuffmanCode<kNumSymbols, kLenMax>::Build()
{
  // This gives a code to at least two symbols: a code must be complete
  memset(Lens, 0, sizeof(Lens));
  Huffman_Generate(Freqs, Codes, Lens, kNumSymbols, kLenMax);
  for (unsigned i = 0; i < kNumSymbols; i++) // the first bit has to be the lowest one
  {
    UInt32 code = Codes[i], reversed = 0;
    for (unsigned k = 0; k < Lens[i]; k++, code >>= 1)
    {
      reversed = (reversed << 1) | (code & 1);
    }
    Codes[i] = reversed;
  }
}

static unsigned GetSlot(UInt32 value)
{
  if (value < 4) return value;
  unsigned numBits = 1; // extra bits
  while ((value >> numBits) >= 4) numBits++;
  return numBits * 2 + (value >> numBits);
}

CEncoder::CEncoder()
{
  MatchFinder_Construct(&_finder);
}

CEncoder::~CEncoder()
{
  MatchFinder_Free(&_finder, &g_Alloc);
}

// Moves the match finder to the next position
CEncoder::CMatch CEncoder::FindMatch(const Byte *data, size_t pos, UInt32 prevDistance)
{
  CMatch best = { 0, 0 };
  UInt32 avail = Inline_MatchFinder_GetNumAvailableBytes(&_finder);
  if (avail > kMaxMatch) avail = kMaxMatch;
  UInt32 num = Bt3Zip_MatchFinder_GetMatches(&_finder, _pairs);

  // the pairs have growing lengths and distances
  if (num != 0)
  {
    num -= 2;
    best.Len = _pairs[num];
    best.Distance = _pairs[num + 1] + 1;
    // one byte less is better if it is much closer
    while (num != 0 && _pairs[num - 2] + 1 == best.Len
        && (_pairs[num - 1] + 1) < (best.Distance >> 7))
    {
      num -= 2;
      best.Len = _pairs[num];
      best.Distance = _pairs[num + 1] + 1;
    }
    if (best.Len < kMinMatch
        || (best.Len == kMinMatch && best.Distance > (1 << 12))) // bytes are shorter
    {
      best.Len = 0;
    }
  }

  if (prevDistance <= pos)
  {
    const Byte *p = data + pos;
    UInt32 len = 0;
    while (len < avail && p[len] == *(p + len - prevDistance)) len++;
    if (len >= kMinMatch && len + 1 >= best.Len)
    {
      best.Len = len;
      best.Distance = 0;
    }
  }
  return best;
}

void CEncoder::WriteLens(unsigned start, unsigned end)
{
  struct CLevel
  {
    Byte Sym;
    Byte NumBits;
    Byte Extra;
  };
  CLevel levels[kNumMainSymbols - kNumLiterals];
  unsigned num = 0;
  const CRunParams runs(start >= kNumLiterals);
  const Byte *lens = _main.Lens;

  for (unsigned i = start; i < end;)
  {
    const Byte len = lens[i];
    unsigned run = 1;
    while (i + run < end && lens[i + run] == len) run++;

    CLevel level = { 0, 0, 0 };
    if (len == 0 && run >= runs.ShortMin)
    {
      const bool isLong = (run >= runs.LongMin);
      const unsigned runMin = isLong ? runs.LongMin : runs.ShortMin;
      level.Sym = (Byte)(isLong ? kLevel_LongZeros : kLevel_ShortZeros);
      level.NumBits = (Byte)(isLong ? runs.LongBits : 4);
      run = MyMin(run, runMin + (1 << level.NumBits) - 1);
      level.Extra = (Byte)(run - runMin);
      levels[num++] = level;
    }
    else
    {
      if (run >= runs.SameMin)
      {
        run = MyMin(run, runs.SameMin + 1);
        level.Sym = kLevel_Same;
        level.NumBits = 1;
        level.Extra = (Byte)(run - runs.SameMin);
        levels[num++] = level;
      }
      else
      {
        run = 1;
      }
      CLevel delta = { 0, 0, 0 };
      delta.Sym = (Byte)((_prevLens[i] + kMainLenMax + 1 - len) % (kMainLenMax + 1));
      levels[num++] = delta;
    }
    i += run;
  }

  CHuffmanCode<kNumLevelSymbols, kLevelLenMax> code;
  code.Init();
  unsigned i;
  for (i = 0; i < num; i++)
  {
    code.Freqs[levels[i].Sym]++;
  }
  code.Build();
  for (i = 0; i < kNumLevelSymbols; i++)
  {
    _bits.WriteBits(code.Lens[i], kNumLevelLenBits);
  }
  for (i = 0; i < num; i++)
  {
    code.Write(_bits, levels[i].Sym);
    _bits.WriteBits(levels[i].Extra, levels[i].NumBits);
  }
}

void CEncoder::WriteBlock()
{
  if (_numTokens == 0) return;
  UInt32 size = 0;
  unsigned i;
  _main.Init();
  _align.Init();
  for (i = 0; i < _numTokens; i++)
  {
    const CToken &t = _tokens[i];
    if (t.Len == 0)
    {
      _main.Freqs[t.Value]++;
      size++;
      continue;
    }
    const unsigned slot = GetSlot(t.Value);
    _main.Freqs[kNumLiterals + GetSlot(t.Len - kMinMatch) * kNumSlots + slot]++;
    if (GetSlotBits(slot) >= kNumAlignBits)
    {
      _align.Freqs[t.Value % kNumAlignSymbols]++;
    }
    size += t.Len;
  }
  _main.Build();
  UInt32 plainBits = 0;
  for (i = 0; i < kNumAlignSymbols; i++)
  {
    plainBits += _align.Freqs[i] * kNumAlignBits;
  }
  _align.Build();
  UInt32 alignedBits = kNumAlignSymbols * kNumAlignLenBits;
  for (i = 0; i < kNumAlignSymbols; i++)
  {
    alignedBits += _align.Freqs[i] * _align.Lens[i];
  }
  const bool isAligned = (alignedBits < plainBits);

  _bits.WriteBits(isAligned ? kBlock_Aligned : kBlock_Verbatim, 3);
  if (isAligned)
  {
    for (i = 0; i < kNumAlignSymbols; i++)
    {
      _bits.WriteBits(_align.Lens[i], kNumAlignLenBits);
    }
  }
  for (i = 0; i < 3; i++)
  {
    _bits.WriteBits((Byte)(size >> (16 - 8 * i)), 8);
  }
  WriteLens(0, kNumLiterals);
  WriteLens(kNumLiterals, kNumMainSymbols);
  memcpy(_prevLens, _main.Lens, sizeof(_prevLens));

  for (i = 0; i < _numTokens; i++)
  {
    const CToken &t = _tokens[i];
    if (t.Len == 0)
    {
      _main.Write(_bits, t.Value);
      continue;
    }
    const unsigned slot = GetSlot(t.Value);
    const unsigned lenSlot = GetSlot(t.Len - kMinMatch);
    _main.Write(_bits, kNumLiterals + lenSlot * kNumSlots + slot);
    const unsigned numBits = GetSlotBits(slot);
    const UInt32 extra = t.Value - GetSlotBase(slot);
    if (isAligned && numBits >= kNumAlignBits)
    {
      _bits.WriteBits(extra >> kNumAlignBits, numBits - kNumAlignBits);
      _align.Write(_bits, extra % kNumAlignSymbols);
    }
    else
    {
      _bits.WriteBits(extra, numBits);
    }
    _bits.WriteBits(t.Len - kMinMatch - GetSlotBase(lenSlot), GetSlotBits(lenSlot));
  }
  _numTokens = 0;
}

HRESULT CEncoder::Encode(const Byte *data, size_t size, Byte *dest, size_t &packSize,
    ICompressProgressInfo *progress)
{
  packSize = 0;
  if (size == 0) return S_OK;
  if (!_tokens) _tokens.Alloc(kNumTokensMax);
  _finder.btMode = 1;
  _finder.numHashBytes = 3;
  _finder.cutValue = kCutValue;
  _finder.directInput = 1;
  _finder.bufferBase = (Byte *)data;
  _finder.directInputRem = size;
  if (!MatchFinder_Create(&_finder, kDistanceMax, 0, kMaxMatch, 0, &g_Alloc))
  {
    return E_OUTOFMEMORY;
  }
  MatchFinder_Init(&_finder);
  memset(_prevLens, 0, sizeof(_prevLens));
  _numTokens = 0;
  _bits.Init(dest, size);

  UInt32 prevDistance = 1;
  CMatch match = FindMatch(data, 0, prevDistance);
  for (size_t pos = 0; pos < size;)
  {
    // the match finder is at pos + 1
    CMatch next = { 0, 0 };
    if (match.Len < kMaxMatch && pos + 1 < size)
    {
      next = FindMatch(data, pos + 1, prevDistance);
    }
    else if (pos + 1 < size)
    {
      Bt3Zip_MatchFinder_Skip(&_finder, 1);
      // now it is at pos + 2, if there is any data
    }

    CToken &token = _tokens[_numTokens++];
    if (match.Len != 0 && match.Len >= next.Len)
    {
      token.Len = (UInt16)match.Len;
      token.Value = (UInt16)match.Distance;
      if (match.Distance != 0) prevDistance = match.Distance;
      Bt3Zip_MatchFinder_Skip(&_finder, match.Len - 2);
      pos += match.Len;
      if (pos < size) match = FindMatch(data, pos, prevDistance);
    }
    else
    {
      token.Len = 0;
      token.Value = data[pos++];
      match = next;
    }

    if (_numTokens == kNumTokensMax)
    {
      WriteBlock();
      if (_bits.IsOverflow()) return S_OK;
      if (progress)
      {
        const UInt64 inSize = pos, outSize = _bits.GetPos();
        RINOK(progress->SetRatioInfo(&inSize, &outSize));
      }
    }
  }
  WriteBlock();
  _bits.Finish();
  if (!_bits.IsOverflow() && _bits.GetPos() < size)
  {
    packSize = _bits.GetPos();
  }
  return S_OK;
}

}}
