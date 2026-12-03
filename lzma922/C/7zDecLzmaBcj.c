/* Restricted 7z decoder, based on Igor Pavlov's public-domain 7zDec.c. */
#include "7z.h"
#include "Bra.h"
#include "LzmaDec.h"

static SRes DecodeLzma(const CSzCoderInfo *coder, UInt64 remaining,
    ILookInStream *stream, Byte *output, size_t size, ISzAlloc *alloc)
{
  CLzmaDec dec;
  SRes res;
  LzmaDec_Construct(&dec);
  RINOK(LzmaDec_AllocateProbs(&dec, coder->Props.data, (unsigned)coder->Props.size, alloc));
  dec.dic = output;
  dec.dicBufSize = size;
  LzmaDec_Init(&dec);
  for (;;)
  {
    const void *input;
    size_t available = 1 << 18;
    size_t consumed, previous = dec.dicPos;
    ELzmaStatus status;
    if (remaining < available)
      available = (size_t)remaining;
    res = stream->Look(stream, &input, &available);
    if (res != SZ_OK)
      break;
    consumed = available;
    res = LzmaDec_DecodeToDic(&dec, size, (const Byte *)input,
        &consumed, LZMA_FINISH_END, &status);
    if (res != SZ_OK)
      break;
    remaining -= consumed;
    if (dec.dicPos == size || (consumed == 0 && previous == dec.dicPos))
    {
      if (dec.dicPos != size || remaining != 0 ||
          (status != LZMA_STATUS_FINISHED_WITH_MARK &&
           status != LZMA_STATUS_MAYBE_FINISHED_WITHOUT_MARK))
        res = SZ_ERROR_DATA;
      break;
    }
    res = stream->Skip(stream, consumed);
    if (res != SZ_OK)
      break;
  }
  LzmaDec_FreeProbs(&dec, alloc);
  return res;
}

SRes SzFolder_Decode(const CSzFolder *folder, const UInt64 *packSizes,
    ILookInStream *stream, UInt64 start, Byte *output, size_t size, ISzAlloc *alloc)
{
  const CSzCoderInfo *coder = folder->Coders;
  Bool bcj = folder->NumCoders == 2;
  if ((folder->NumCoders != 1 && !bcj) ||
      coder[0].MethodID != 0x30101 ||
      coder[0].NumInStreams != 1 || coder[0].NumOutStreams != 1 ||
      folder->NumPackStreams != 1 || folder->PackStreams[0] != 0 ||
      folder->NumBindPairs != (UInt32)bcj || folder->UnpackSizes[0] != size)
    return SZ_ERROR_UNSUPPORTED;
  if (bcj && (coder[1].MethodID != 0x03030103 || coder[1].Props.size != 0 ||
      coder[1].NumInStreams != 1 || coder[1].NumOutStreams != 1 ||
      folder->BindPairs[0].InIndex != 1 || folder->BindPairs[0].OutIndex != 0))
    return SZ_ERROR_UNSUPPORTED;
  RINOK(LookInStream_SeekTo(stream, start));
  RINOK(DecodeLzma(coder, packSizes[0], stream, output, size, alloc));
  if (bcj)
  {
    UInt32 state;
    x86_Convert_Init(state);
    x86_Convert(output, size, 0, &state, 0);
  }
  return SZ_OK;
}
