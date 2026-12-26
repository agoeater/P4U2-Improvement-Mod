#include "music_decode.hpp"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace p4im::win {

namespace {

template <typename T>
struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
    T** operator&() { return &p; }
};

// Media Foundation の無い Windows（N エディション）でもゲームが起動するよう、使うときに読み込む
struct Mf {
    decltype(&MFStartup) startup = nullptr;
    decltype(&MFShutdown) shutdown = nullptr;
    decltype(&MFCreateMediaType) mediaType = nullptr;
    decltype(&MFCreateSourceReaderFromURL) reader = nullptr;
    bool ok = false;
    Mf() {
        const HMODULE plat = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), rw = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!plat || !rw) return;
        startup = reinterpret_cast<decltype(startup)>(GetProcAddress(plat, "MFStartup"));
        shutdown = reinterpret_cast<decltype(shutdown)>(GetProcAddress(plat, "MFShutdown"));
        mediaType = reinterpret_cast<decltype(mediaType)>(GetProcAddress(plat, "MFCreateMediaType"));
        reader = reinterpret_cast<decltype(reader)>(GetProcAddress(rw, "MFCreateSourceReaderFromURL"));
        ok = startup && shutdown && mediaType && reader && SUCCEEDED(startup(MF_VERSION, MFSTARTUP_LITE));
    }
    ~Mf() { if (ok) shutdown(); }
};

constexpr DWORD kAudio = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), kAll = static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);

bool choose(const Mf& mf, IMFSourceReader* r, bool cd) {  // cd = 44.1kHz ステレオ
    Com<IMFMediaType> t;
    if (FAILED(mf.mediaType(&t)) || FAILED(t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) || FAILED(t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) ||
        FAILED(t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16))) return false;
    if (cd) {
        t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
        t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        t->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        t->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 44100 * 4);
    }
    return SUCCEEDED(r->SetCurrentMediaType(kAudio, nullptr, t.p));
}

MusicError decode(const Mf& mf, const wchar_t* path, uint8_t* dst, size_t capacity, Music* out, const std::atomic<bool>& cancel) {
    Com<IMFSourceReader> r;
    if (FAILED(mf.reader(path, nullptr, &r))) return MusicError::Unsupported;
    r->SetStreamSelection(kAll, FALSE);
    if (FAILED(r->SetStreamSelection(kAudio, TRUE)) || (!choose(mf, r.p, true) && !choose(mf, r.p, false))) return MusicError::Unsupported;
    Com<IMFMediaType> t;
    UINT32 rate = 0, channels = 0, bits = 0;
    if (FAILED(r->GetCurrentMediaType(kAudio, &t)) || FAILED(t->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) ||
        FAILED(t->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) || FAILED(t->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits)) || bits != 16 || channels < 1 || channels > 2)
        return MusicError::Unsupported;
    size_t n = 0, committed = 0;
    double sum = 0;
    int peak = 0;
    for (;;) {
        if (cancel) return MusicError::Cancelled;
        DWORD flags = 0;
        Com<IMFSample> s;
        if (FAILED(r->ReadSample(kAudio, 0, nullptr, &flags, nullptr, &s)) || flags & MF_SOURCE_READERF_ERROR) {
            if (n > size_t{rate} * channels * 2 * 10) break;  // 終わりのほうだけ壊れている曲は、読めたところまで使う
            return MusicError::Unsupported;
        }
        if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)) break;
        if (!s.p) continue;
        Com<IMFMediaBuffer> b;
        BYTE* data = nullptr;
        DWORD len = 0;
        if (FAILED(s->ConvertToContiguousBuffer(&b)) || FAILED(b->Lock(&data, nullptr, &len))) return MusicError::Unsupported;
        MusicError e = MusicError::None;
        if (n + len > capacity) e = MusicError::TooLong;
        else if (n + len > committed) {
            const size_t more = std::min(capacity, (n + len + 0xFFFFFF) & ~size_t{0xFFFFFF});
            if (VirtualAlloc(dst, more, MEM_COMMIT, PAGE_READWRITE)) committed = more;
            else e = MusicError::NoMemory;
        }
        if (e == MusicError::None) {
            std::memcpy(dst + n, data, len);
            for (DWORD i = 0; i + 1 < len; i += 2) {
                int16_t v;
                std::memcpy(&v, data + i, 2);
                peak = std::max(peak, std::abs(static_cast<int>(v)));
                sum += static_cast<double>(v) * v;
            }
            n += len;
        }
        b->Unlock();
        if (e != MusicError::None) return e;
    }
    n -= n % (channels * 2);
    if (n < rate * channels) return MusicError::Unsupported;  // 0.5 秒より短い
    *out = {static_cast<uint32_t>(n), static_cast<int>(rate), static_cast<int>(channels), std::sqrt(sum / static_cast<double>(n / 2)) / 32768, peak / 32768.0};
    return MusicError::None;
}

}  // namespace

MusicError decodeMusic(const wchar_t* path, uint8_t* dst, size_t capacity, Music* out, const std::atomic<bool>& cancel) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    MusicError e = MusicError::Unsupported;
    {
        const Mf mf;
        if (mf.ok) e = decode(mf, path, dst, capacity, out, cancel);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return e;
}

void applyGain(uint8_t* pcm, size_t bytes, double gain) {
    for (size_t i = 0; i + 1 < bytes; i += 2) {
        int16_t v;
        std::memcpy(&v, pcm + i, 2);
        v = static_cast<int16_t>(std::clamp(std::lround(v * gain), -32768L, 32767L));
        std::memcpy(pcm + i, &v, 2);
    }
}

}  // namespace p4im::win
