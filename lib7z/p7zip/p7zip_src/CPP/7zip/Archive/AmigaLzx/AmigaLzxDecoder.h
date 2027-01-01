// AmigaLzxDecoder.h -- unpacks the data of Amiga LZX archives
// 2027-01-01 : Marcin Labenski

#ifndef __ARCHIVE_AMIGA_LZX_DECODER_H
#define __ARCHIVE_AMIGA_LZX_DECODER_H

#include "../../../Common/MyBuffer.h"

#include "../../ICoder.h"

#include "../../Common/InBuffer.h"

#include "../../Compress/BitlDecoder.h"
#include "../../Compress/HuffmanDecoder.h"

#include "AmigaLzx.h"

namespace NArchive {
namespace NAmigaLzx {

// Gives the two bytes of each 16-bit word in reverse order
class CWordInBuffer
{
  CInBuffer _stream;
  Byte _highByte;
  bool _hasHighByte;
public:
  UInt32 NumExtraBytes; // read after the end of the stream

  bool Create(UInt32 bufSize) { return _stream.Create(bufSize); }
  void SetStream(ISequentialInStream *stream) { _stream.SetStream(stream); }
  void Init()
  {
    _stream.Init();
    _hasHighByte = false;
    NumExtraBytes = 0;
  }
  Byte ReadByte()
  {
    if (_hasHighByte)
    {
      _hasHighByte = false;
      return _highByte;
    }
    Byte lowByte;
    if (!_stream.ReadByte(_highByte) || !_stream.ReadByte(lowByte))
    {
      NumExtraBytes++;
      return 0;
    }
    _hasHighByte = true;
    return lowByte;
  }
  UInt64 GetProcessedSize() const { return _stream.GetProcessedSize(); }
};

class CDecoder
{
  NBitl::CDecoder<CWordInBuffer> _bits;
  NCompress::NHuffman::CDecoder<kMainLenMax, kNumMainSymbols> _mainDecoder;
  NCompress::NHuffman::CDecoder<kAlignLenMax, kNumAlignSymbols, 7> _alignDecoder;
  NCompress::NHuffman::CDecoder<kLevelLenMax, kNumLevelSymbols> _levelDecoder;
  Byte _mainLens[kNumMainSymbols];

  CByteBuffer _window;
  UInt32 _pos;          // in the window
  UInt64 _rem;          // number of bytes still to unpack
  UInt64 _outSize;
  ISequentialOutStream *_outStream;
  ICompressProgressInfo *_progress;

  bool ReadLens(unsigned start, unsigned end);
  bool ReadCodes();
  HRESULT Flush();
  HRESULT CodeBlock(bool isAligned, UInt32 size, UInt32 &distance);
  HRESULT CodeBlocks();

public:
  // Unpacks the first outSize bytes. S_FALSE: the data is damaged; everything
  // that was unpacked before the error is still written
  HRESULT Code(ISequentialInStream *inStream, ISequentialOutStream *outStream,
      UInt64 outSize, ICompressProgressInfo *progress);
};

}}

#endif
