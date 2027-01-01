// AmigaLzxWriter.h -- writes Amiga LZX archives
// 2027-01-01 : Marcin Labenski

#ifndef __ARCHIVE_AMIGA_LZX_WRITER_H
#define __ARCHIVE_AMIGA_LZX_WRITER_H

#include "../../../Common/MyBuffer.h"

#include "AmigaLzx.h"
#include "AmigaLzxEncoder.h"

namespace NArchive {
namespace NAmigaLzx {

UInt32 FileTimeToDate(const FILETIME &utc);

// Small files are collected, and packed together
class CArchiveWriter
{
  ISequentialOutStream *_stream;
  bool _store;
  CEncoder _encoder;
  CObjectVector<CItem> _items; // the files that are collected
  CByteBuffer _data;           // and their contents
  size_t _dataSize;

  HRESULT WriteOne(CItem &item, const Byte *data, ICompressProgressInfo *progress);

public:
  CArchiveWriter(ISequentialOutStream *stream, bool store):
      _stream(stream), _store(store), _dataSize(0) {}

  // header = NULL: a new archive
  HRESULT WriteArcHeader(const Byte *header);
  // The packed size, method, flags and checksum of the item are set here
  HRESULT AddItem(const CItem &item, const Byte *data, ICompressProgressInfo *progress);
  // Writes what was collected. It must be called at the end, and before
  // anything else is written to the stream
  HRESULT Flush(ICompressProgressInfo *progress);
  // Only the header, as it is
  HRESULT WriteItemHeader(const CItem &item);
};

}}

#endif
