// AmigaLzxDecoder.cpp -- unpacks the data of Amiga LZX archives
// 2027-01-01 : Marcin Labenski

#include "StdAfx.h"

#include "../../Common/StreamUtils.h"

#include "AmigaLzxDecoder.h"

namespace NArchive {
namespace NAmigaLzx {

bool CDecoder::ReadLens(unsigned i, unsigned end)
{
  Byte levelLens[kNumLevelSymbols];
  for (unsigned k = 0; k < kNumLevelSymbols; k++)
  {
    levelLens[k] = (Byte)_bits.ReadBits(kNumLevelLenBits);
  }
  if (!_levelDecoder.BuildFull(levelLens)) return false;

  const CRunParams runs(i >= kNumLiterals);
  while (i < end)
  {
    if (_bits.ExtraBitsWereRead()) return false;
    UInt32 sym = _levelDecoder.Decode(&_bits);
    unsigned num = 1;
    Byte len = 0;
    if (sym == kLevel_ShortZeros)
    {
      num = runs.ShortMin + _bits.ReadBits(4);
    }
    else if (sym == kLevel_LongZeros)
    {
      num = runs.LongMin + _bits.ReadBits(runs.LongBits);
    }
    else
    {
      if (sym == kLevel_Same)
      {
        num = runs.SameMin + _bits.ReadBits(1);
        sym = _levelDecoder.Decode(&_bits);
      }
      if (sym > kMainLenMax) return false;
      len = (Byte)((_mainLens[i] + kMainLenMax + 1 - sym) % (kMainLenMax + 1));
    }
    if (num > end - i) return false;
    memset(_mainLens + i, len, num);
    i += num;
  }
  return true;
}

bool CDecoder::ReadCodes()
{
  return ReadLens(0, kNumLiterals)
      && ReadLens(kNumLiterals, kNumMainSymbols)
      && _mainDecoder.BuildFull(_mainLens);
}

HRESULT CDecoder::Flush()
{
  const UInt32 size = _pos;
  _pos = 0;
  RINOK(WriteStream(_outStream, _window, size));
  if (_progress)
  {
    const UInt64 inSize = _bits.GetProcessedSize();
    const UInt64 outSize = _outSize - _rem;
    return _progress->SetRatioInfo(&inSize, &outSize);
  }
  return S_OK;
}

HRESULT CDecoder::CodeBlock(bool isAligned, UInt32 size, UInt32 &distance)
{
  while (size != 0 && _rem != 0)
  {
    if (_bits.ExtraBitsWereRead_Fast()) return S_FALSE;
    UInt32 sym = _mainDecoder.Decode(&_bits);
    if (sym < kNumLiterals)
    {
      _window[_pos++] = (Byte)sym;
      size--;
      _rem--;
      if (_pos == kWindowSize)
      {
        RINOK(Flush());
      }
      continue;
    }
    sym -= kNumLiterals;
    if (sym >= kNumMainSymbols - kNumLiterals) return S_FALSE;

    const unsigned slot = sym % kNumSlots;
    if (slot != 0)
    {
      const unsigned numBits = GetSlotBits(slot);
      distance = GetSlotBase(slot);
      if (isAligned && numBits >= kNumAlignBits)
      {
        distance += _bits.ReadBits(numBits - kNumAlignBits) << kNumAlignBits;
        const UInt32 low = _alignDecoder.Decode(&_bits);
        if (low >= kNumAlignSymbols) return S_FALSE;
        distance += low;
      }
      else
        distance += _bits.ReadBits(numBits);
    }
    const unsigned lenSlot = sym / kNumSlots;
    UInt32 len = kMinMatch + GetSlotBase(lenSlot) + _bits.ReadBits(GetSlotBits(lenSlot));
    if (len > size || _bits.ExtraBitsWereRead()) return S_FALSE;
    size -= len;
    if (len > _rem) len = (UInt32)_rem;
    _rem -= len;
    // A distance can go before the start of the data: there are zeros
    UInt32 src = (_pos - distance) & (kWindowSize - 1);
    do
    {
      _window[_pos++] = _window[src];
      src = (src + 1) & (kWindowSize - 1);
      if (_pos == kWindowSize)
      {
        RINOK(Flush());
      }
    }
    while (--len != 0);
  }
  return S_OK;
}

HRESULT CDecoder::CodeBlocks()
{
  UInt32 distance = 1;
  bool haveCodes = false;
  while (_rem != 0)
  {
    const UInt32 type = _bits.ReadBits(3);
    if (type < kBlock_SameCodes || type > kBlock_Aligned) return S_FALSE;
    if (type == kBlock_Aligned)
    {
      Byte lens[kNumAlignSymbols];
      for (unsigned i = 0; i < kNumAlignSymbols; i++)
      {
        lens[i] = (Byte)_bits.ReadBits(kNumAlignLenBits);
      }
      if (!_alignDecoder.BuildFull(lens)) return S_FALSE;
    }
    UInt32 size = 0;
    for (unsigned i = 0; i < 3; i++)
    {
      size = (size << 8) | _bits.ReadBits(8);
    }
    if (type != kBlock_SameCodes) haveCodes = ReadCodes();
    if (!haveCodes || _bits.ExtraBitsWereRead()) return S_FALSE;
    RINOK(CodeBlock(type == kBlock_Aligned, size, distance));
  }
  return _bits.ExtraBitsWereRead() ? S_FALSE : S_OK;
}

HRESULT CDecoder::Code(ISequentialInStream *inStream, ISequentialOutStream *outStream,
    UInt64 outSize, ICompressProgressInfo *progress)
{
  if (!_bits.Create(1 << 16)) return E_OUTOFMEMORY;
  _window.AllocAtLeast(kWindowSize);
  memset(_window, 0, kWindowSize);
  memset(_mainLens, 0, sizeof(_mainLens));
  _pos = 0;
  _rem = _outSize = outSize;
  _outStream = outStream;
  _progress = progress;
  _bits.SetStream(inStream);
  _bits.Init();
  try
  {
    const HRESULT res = CodeBlocks();
    if (res != S_OK && res != S_FALSE) return res;
    RINOK(Flush());
    return res;
  }
  catch(const CInBufferException &e) { return e.ErrorCode; }
}

}}
