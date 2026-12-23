#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#undef min
#undef max
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace AudioDecoder {

struct DecodedPcm {
 WAVEFORMATEX format{};
 std::vector<uint8_t> pcmBytes;
};

constexpr size_t MaxDecodedPcmBytes = 64u * 1024u * 1024u;

inline uint16_t ReadU16(const uint8_t* p) {
 uint16_t v = 0;
 std::memcpy(&v, p, sizeof(v));
 return v;
}

inline uint32_t ReadU32(const uint8_t* p) {
 uint32_t v = 0;
 std::memcpy(&v, p, sizeof(v));
 return v;
}

inline int16_t ClampToI16(float sample) {
 const float scaled = std::clamp(sample, -1.0f, 1.0f) * 32767.0f;
 return static_cast<int16_t>(std::lround(scaled));
}

inline void ApplyLoopDeclick(DecodedPcm& decoded) {
 if (decoded.format.wFormatTag != WAVE_FORMAT_PCM || decoded.format.wBitsPerSample != 16 ||
     decoded.format.nChannels == 0 || decoded.format.nSamplesPerSec == 0) {
  return;
 }
 const size_t frameBytes = static_cast<size_t>(decoded.format.nChannels) * 2u;
 if (frameBytes == 0 || decoded.pcmBytes.size() < frameBytes * 16u) return;
 const size_t totalFrames = decoded.pcmBytes.size() / frameBytes;
 const size_t fadeFrames = std::min<size_t>(
  std::max<size_t>(1u, static_cast<size_t>(decoded.format.nSamplesPerSec) / 500u),
  totalFrames / 8u);
 if (fadeFrames < 2u) return;

 auto* samples = reinterpret_cast<int16_t*>(decoded.pcmBytes.data());
 const size_t ch = decoded.format.nChannels;
 for (size_t f = 0; f < fadeFrames; ++f) {
  const float gain = static_cast<float>(f) / static_cast<float>(fadeFrames);
  const size_t head = f * ch;
  const size_t tail = (totalFrames - 1u - f) * ch;
  for (size_t c = 0; c < ch; ++c) {
   samples[head + c] = static_cast<int16_t>(std::lround(samples[head + c] * gain));
   samples[tail + c] = static_cast<int16_t>(std::lround(samples[tail + c] * gain));
  }
 }
}

inline bool DecodeWavBytes(const std::vector<uint8_t>& raw, DecodedPcm& out) {
 if (raw.size() < 12 || std::memcmp(raw.data(), "RIFF", 4) != 0 ||
     std::memcmp(raw.data() + 8, "WAVE", 4) != 0) {
  return false;
 }

 uint16_t formatTag = 0;
 uint16_t channels = 0;
 uint32_t sampleRate = 0;
 uint16_t bitsPerSample = 0;
 bool isFloat = false;
 bool hasFmt = false;
 size_t dataOffset = 0;
 size_t dataBytes = 0;

 for (size_t pos = 12; pos + 8 <= raw.size();) {
  const uint32_t chunkSize = ReadU32(raw.data() + pos + 4);
  const size_t payload = pos + 8;
  if (chunkSize > raw.size() - payload) break;

  if (std::memcmp(raw.data() + pos, "fmt ", 4) == 0 && chunkSize >= 16) {
   formatTag = ReadU16(raw.data() + payload);
   channels = ReadU16(raw.data() + payload + 2);
   sampleRate = ReadU32(raw.data() + payload + 4);
   bitsPerSample = ReadU16(raw.data() + payload + 14);
   isFloat = (formatTag == WAVE_FORMAT_IEEE_FLOAT);
   if (formatTag == WAVE_FORMAT_EXTENSIBLE && chunkSize >= 40) {
    GUID subFormat{};
    std::memcpy(&subFormat, raw.data() + payload + 24, sizeof(GUID));
    if (IsEqualGUID(subFormat, KSDATAFORMAT_SUBTYPE_PCM)) {
     formatTag = WAVE_FORMAT_PCM;
     isFloat = false;
    } else if (IsEqualGUID(subFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)) {
     formatTag = WAVE_FORMAT_IEEE_FLOAT;
     isFloat = true;
    }
   }
   hasFmt = true;
  } else if (std::memcmp(raw.data() + pos, "data", 4) == 0) {
   dataOffset = payload;
   dataBytes = chunkSize;
  }
  pos = payload + static_cast<size_t>(chunkSize) + (chunkSize & 1u);
 }

 if (!hasFmt || dataBytes == 0 || channels == 0 || channels > 8 ||
     sampleRate < 8000 || sampleRate > 192000) {
  return false;
 }
 if (formatTag != WAVE_FORMAT_PCM && formatTag != WAVE_FORMAT_IEEE_FLOAT) {
  return false;
 }

 const size_t bytesPerSample = bitsPerSample / 8u;
 if (bytesPerSample == 0 || (bitsPerSample % 8u) != 0) return false;
 if (isFloat && bitsPerSample != 32 && bitsPerSample != 64) return false;
 if (!isFloat && bitsPerSample != 8 && bitsPerSample != 16 && bitsPerSample != 24 && bitsPerSample != 32) {
  return false;
 }

 const size_t srcFrameBytes = bytesPerSample * channels;
 if (srcFrameBytes == 0) return false;
 const size_t totalFrames = dataBytes / srcFrameBytes;
 if (totalFrames == 0) return false;

 const uint16_t outChannels = channels >= 2 ? 2 : 1;
 const size_t outBytes = totalFrames * outChannels * 2u;
 if (outBytes == 0 || outBytes > MaxDecodedPcmBytes) return false;

 out.format = {};
 out.format.wFormatTag = WAVE_FORMAT_PCM;
 out.format.nChannels = outChannels;
 out.format.nSamplesPerSec = sampleRate;
 out.format.wBitsPerSample = 16;
 out.format.nBlockAlign = static_cast<WORD>(outChannels * 2u);
 out.format.nAvgBytesPerSec = sampleRate * out.format.nBlockAlign;
 out.format.cbSize = 0;

 // Fast path: already 16-bit PCM mono or stereo.
 if (!isFloat && bitsPerSample == 16 && channels == outChannels) {
  out.pcmBytes.assign(raw.begin() + static_cast<ptrdiff_t>(dataOffset),
                      raw.begin() + static_cast<ptrdiff_t>(dataOffset + outBytes));
  return true;
 }

 out.pcmBytes.resize(outBytes);
 auto* dst = reinterpret_cast<int16_t*>(out.pcmBytes.data());
 const uint8_t* src = raw.data() + dataOffset;

 auto readSampleNorm = [&](const uint8_t* p) -> float {
  if (isFloat) {
   if (bitsPerSample == 32) {
    float v = 0.f;
    std::memcpy(&v, p, sizeof(v));
    return v;
   }
   double v = 0.0;
   std::memcpy(&v, p, sizeof(v));
   return static_cast<float>(v);
  }
  if (bitsPerSample == 8) {
   return (static_cast<int>(p[0]) - 128) / 128.0f;
  }
  if (bitsPerSample == 16) {
   int16_t v = 0;
   std::memcpy(&v, p, sizeof(v));
   return static_cast<float>(v) / 32768.0f;
  }
  if (bitsPerSample == 24) {
   int32_t v = (static_cast<int32_t>(p[0])) |
               (static_cast<int32_t>(p[1]) << 8) |
               (static_cast<int32_t>(static_cast<int8_t>(p[2])) << 16);
   return static_cast<float>(v) / 8388608.0f;
  }
  int32_t v = 0;
  std::memcpy(&v, p, sizeof(v));
  return static_cast<float>(static_cast<double>(v) / 2147483648.0);
 };

 for (size_t f = 0; f < totalFrames; ++f) {
  const uint8_t* frame = src + f * srcFrameBytes;
  if (outChannels == 1) {
   dst[f] = ClampToI16(readSampleNorm(frame));
  } else {
   float left = readSampleNorm(frame);
   float right = readSampleNorm(frame + bytesPerSample);
   if (channels > 2) {
    // Simple downmix fold of extra channels into L/R.
    for (uint16_t c = 2; c < channels; ++c) {
     const float extra = readSampleNorm(frame + c * bytesPerSample) * 0.5f;
     left += extra;
     right += extra;
    }
   }
   dst[f * 2u] = ClampToI16(left);
   dst[f * 2u + 1u] = ClampToI16(right);
  }
 }
 return true;
}

inline bool DecodeWithMediaFoundation(const std::filesystem::path& filePath,
                                      DecodedPcm& out,
                                      std::string& errorOut) {
 using FnMFStartup = HRESULT(STDAPICALLTYPE*)(ULONG, DWORD);
 using FnMFShutdown = HRESULT(STDAPICALLTYPE*)();
 using FnMFCreateMediaType = HRESULT(STDAPICALLTYPE*)(IMFMediaType**);
 using FnMFCreateWaveFormatExFromMFMediaType = HRESULT(STDAPICALLTYPE*)(IMFMediaType*, WAVEFORMATEX**, UINT32*, UINT32);
 using FnMFCreateSourceReaderFromURL = HRESULT(STDAPICALLTYPE*)(LPCWSTR, IMFAttributes*, IMFSourceReader**);

 HMODULE mfplat = LoadLibraryW(L"mfplat.dll");
 HMODULE mfreadwrite = LoadLibraryW(L"mfreadwrite.dll");
 if (!mfplat || !mfreadwrite) {
  if (mfreadwrite) FreeLibrary(mfreadwrite);
  if (mfplat) FreeLibrary(mfplat);
  errorOut = "系統缺少 Media Foundation 元件";
  return false;
 }

 auto pMFStartup = reinterpret_cast<FnMFStartup>(GetProcAddress(mfplat, "MFStartup"));
 auto pMFShutdown = reinterpret_cast<FnMFShutdown>(GetProcAddress(mfplat, "MFShutdown"));
 auto pMFCreateMediaType = reinterpret_cast<FnMFCreateMediaType>(GetProcAddress(mfplat, "MFCreateMediaType"));
 auto pMFCreateWfx = reinterpret_cast<FnMFCreateWaveFormatExFromMFMediaType>(
  GetProcAddress(mfplat, "MFCreateWaveFormatExFromMFMediaType"));
 auto pMFCreateReader = reinterpret_cast<FnMFCreateSourceReaderFromURL>(
  GetProcAddress(mfreadwrite, "MFCreateSourceReaderFromURL"));

 auto cleanupModules = [&]() {
  FreeLibrary(mfreadwrite);
  FreeLibrary(mfplat);
 };

 if (!pMFStartup || !pMFShutdown || !pMFCreateMediaType || !pMFCreateWfx || !pMFCreateReader) {
  cleanupModules();
  errorOut = "無法載入 Media Foundation 解碼函式";
  return false;
 }

 const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
 const bool coInit = SUCCEEDED(coHr);

 if (FAILED(pMFStartup(MF_VERSION, MFSTARTUP_LITE))) {
  if (coInit) CoUninitialize();
  cleanupModules();
  errorOut = "Media Foundation 初始化失敗";
  return false;
 }

 IMFSourceReader* reader = nullptr;
 IMFMediaType* partialType = nullptr;
 IMFMediaType* actualType = nullptr;
 WAVEFORMATEX* wfx = nullptr;
 bool ok = false;

 do {
  if (FAILED(pMFCreateReader(filePath.c_str(), nullptr, &reader)) || !reader) {
   errorOut = "無法開啟音訊檔案（格式不支援或檔案損壞）";
   break;
  }
  reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
  if (FAILED(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE))) {
   errorOut = "找不到音訊軌";
   break;
  }
  if (FAILED(pMFCreateMediaType(&partialType)) || !partialType) {
   errorOut = "建立解碼媒體格式失敗";
   break;
  }
  partialType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
  partialType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
  partialType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
  if (FAILED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, partialType))) {
   errorOut = "無法將音檔解碼為 PCM";
   break;
  }
  if (FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &actualType)) || !actualType) {
   errorOut = "無法取得解碼後音訊格式";
   break;
  }
  UINT32 wfxSize = 0;
  if (FAILED(pMFCreateWfx(actualType, &wfx, &wfxSize, MFWaveFormatExConvertFlag_ForceExtensible)) || !wfx) {
   if (FAILED(pMFCreateWfx(actualType, &wfx, &wfxSize, MFWaveFormatExConvertFlag_Normal)) || !wfx) {
    errorOut = "無法轉換解碼格式";
    break;
   }
  }
  if (wfx->nChannels == 0 || wfx->nSamplesPerSec < 8000 || wfx->wBitsPerSample != 16) {
   errorOut = "不支援的解碼後音訊參數";
   break;
  }

  std::vector<uint8_t> pcm;
  for (;;) {
   DWORD flags = 0;
   IMFSample* sample = nullptr;
   const HRESULT hr = reader->ReadSample(
    static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr, &sample);
   if (FAILED(hr)) {
    if (sample) sample->Release();
    errorOut = "讀取音訊資料失敗";
    pcm.clear();
    break;
   }
   if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
    if (sample) sample->Release();
    break;
   }
   if (sample) {
    IMFMediaBuffer* buf = nullptr;
    if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
     BYTE* ptr = nullptr;
     DWORD len = 0;
     if (SUCCEEDED(buf->Lock(&ptr, nullptr, &len)) && ptr && len > 0) {
      if (pcm.size() + len <= MaxDecodedPcmBytes) {
       pcm.insert(pcm.end(), ptr, ptr + len);
      } else {
       const size_t remain = MaxDecodedPcmBytes - pcm.size();
       if (remain > 0) pcm.insert(pcm.end(), ptr, ptr + remain);
       buf->Unlock();
       buf->Release();
       sample->Release();
       break;
      }
      buf->Unlock();
     }
     buf->Release();
    }
    sample->Release();
   }
  }

  if (pcm.empty()) {
   if (errorOut.empty()) errorOut = "音檔內容為空";
   break;
  }

  // Normalize to standard WAVE_FORMAT_PCM 16-bit (mono or stereo).
  const uint16_t srcCh = wfx->nChannels;
  const uint16_t dstCh = srcCh >= 2 ? 2 : 1;
  out.format = {};
  out.format.wFormatTag = WAVE_FORMAT_PCM;
  out.format.nChannels = dstCh;
  out.format.nSamplesPerSec = wfx->nSamplesPerSec;
  out.format.wBitsPerSample = 16;
  out.format.nBlockAlign = static_cast<WORD>(dstCh * 2u);
  out.format.nAvgBytesPerSec = out.format.nSamplesPerSec * out.format.nBlockAlign;
  out.format.cbSize = 0;

  if (srcCh == dstCh) {
   const size_t aligned = pcm.size() - (pcm.size() % out.format.nBlockAlign);
   pcm.resize(aligned);
   out.pcmBytes = std::move(pcm);
  } else {
   const size_t srcFrameBytes = static_cast<size_t>(srcCh) * 2u;
   const size_t totalFrames = pcm.size() / srcFrameBytes;
   out.pcmBytes.resize(totalFrames * dstCh * 2u);
   const auto* src = reinterpret_cast<const int16_t*>(pcm.data());
   auto* dst = reinterpret_cast<int16_t*>(out.pcmBytes.data());
   for (size_t f = 0; f < totalFrames; ++f) {
    float l = static_cast<float>(src[f * srcCh]) / 32768.0f;
    float r = static_cast<float>(src[f * srcCh + 1u]) / 32768.0f;
    for (uint16_t c = 2; c < srcCh; ++c) {
     const float ex = static_cast<float>(src[f * srcCh + c]) / 32768.0f * 0.5f;
     l += ex;
     r += ex;
    }
    dst[f * 2u] = ClampToI16(l);
    dst[f * 2u + 1u] = ClampToI16(r);
   }
  }
  ok = !out.pcmBytes.empty();
 } while (false);

 if (wfx) CoTaskMemFree(wfx);
 if (actualType) actualType->Release();
 if (partialType) partialType->Release();
 if (reader) reader->Release();
 pMFShutdown();
 if (coInit) CoUninitialize();
 cleanupModules();
 return ok;
}

inline bool DecodeFile(const std::filesystem::path& filePath,
                       DecodedPcm& out,
                       bool loopDeclick,
                       std::string& errorOut) {
 errorOut.clear();
 out = {};
 std::error_code ec;
 if (!std::filesystem::is_regular_file(filePath, ec) || ec) {
  errorOut = "找不到音檔";
  return false;
 }
 const auto fileSize = std::filesystem::file_size(filePath, ec);
 if (ec || fileSize == 0 || fileSize > MaxDecodedPcmBytes) {
  errorOut = "音檔大小無效";
  return false;
 }

 // Fast path: read header and try native WAV decoding first.
 std::ifstream in(filePath, std::ios::binary);
 if (!in.good()) {
  errorOut = "無法讀取音檔";
  return false;
 }
 std::vector<uint8_t> raw(static_cast<size_t>(fileSize));
 in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
 if (!in) {
  errorOut = "讀取音檔不完整";
  return false;
 }

 if (raw.size() >= 12 && std::memcmp(raw.data(), "RIFF", 4) == 0 &&
     std::memcmp(raw.data() + 8, "WAVE", 4) == 0) {
  if (DecodeWavBytes(raw, out)) {
   if (loopDeclick) ApplyLoopDeclick(out);
   return true;
  }
 }

 if (DecodeWithMediaFoundation(filePath, out, errorOut)) {
  if (loopDeclick) ApplyLoopDeclick(out);
  return true;
 }
 if (errorOut.empty()) errorOut = "不支援或無法解碼此音訊檔案";
 return false;
}

} // namespace AudioDecoder
