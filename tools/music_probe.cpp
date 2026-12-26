// 曲の取り込みを、ゲームを起動せずに確かめる。
//   music_probe pack <曲> <出力.pac>       取り込みと同じ読み方・組み立て方で .pac を作る
//   music_probe pick <写す先> <曲 か cancel>  「曲を追加」の画面を出し、自動で選んで（取り消して）写す
//   music_probe encode <元.wav> <出力>     確かめ用の曲を作る（.mp3 / .m4a / .wma / .flac）
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>

#include "../src/core/bgm_pack.hpp"
#include "../src/win/music_decode.hpp"
#include "../src/win/music_picker.hpp"

using namespace p4im;

static int fail(const char* what, long hr = 0) { std::printf("NG %s 0x%08lX\n", what, hr); return 1; }

static int encode(const wchar_t* in, const wchar_t* out) {
    MFStartup(MF_VERSION);
    const std::wstring name(out), ext = name.substr(name.find_last_of(L'.'));
    const GUID sub = ext == L".mp3" ? MFAudioFormat_MP3 : ext == L".m4a" ? MFAudioFormat_AAC : ext == L".flac" ? MFAudioFormat_FLAC : MFAudioFormat_WMAudioV8;
    IMFSourceReader* r = nullptr;
    HRESULT hr = MFCreateSourceReaderFromURL(in, nullptr, &r);
    if (FAILED(hr)) return fail("open", hr);
    IMFMediaType* pcm = nullptr;
    r->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &pcm);
    UINT32 rate = 0, ch = 0;
    pcm->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    pcm->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
    IMFCollection* types = nullptr;
    hr = MFTranscodeGetAudioOutputAvailableTypes(sub, MFT_ENUM_FLAG_ALL, nullptr, &types);
    if (FAILED(hr)) return fail("types", hr);
    IMFMediaType* pick = nullptr;
    DWORD n = 0;
    types->GetElementCount(&n);
    for (DWORD i = 0; i < n; ++i) {
        IUnknown* u = nullptr;
        types->GetElement(i, &u);
        IMFMediaType* t = nullptr;
        u->QueryInterface(IID_PPV_ARGS(&t));
        UINT32 tr = 0, tc = 0, best = 0, b = 0, bits = 16;
        t->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &tr);
        t->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &tc);
        t->GetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &b);
        t->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
        if (pick) pick->GetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &best);
        if (tr == rate && tc == ch && (sub != MFAudioFormat_FLAC || bits == 16) && (!pick || b > best)) pick = t;
    }
    if (!pick) return fail("no type");
    IMFSinkWriter* w = nullptr;
    DWORD s = 0;
    if (FAILED(hr = MFCreateSinkWriterFromURL(out, nullptr, nullptr, &w)) || FAILED(hr = w->AddStream(pick, &s)) || FAILED(hr = w->SetInputMediaType(s, pcm, nullptr)) ||
        FAILED(hr = w->BeginWriting())) return fail("writer", hr);
    for (;;) {
        DWORD flags = 0;
        LONGLONG at = 0;
        IMFSample* smp = nullptr;
        if (FAILED(hr = r->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, &at, &smp))) return fail("read", hr);
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (smp && FAILED(hr = w->WriteSample(s, smp))) return fail("write", hr);
        if (smp) smp->Release();
    }
    if (FAILED(hr = w->Finalize())) return fail("finalize", hr);
    return 0;
}

static BOOL CALLBACK findDialog(HWND h, LPARAM out) {
    DWORD pid = 0;
    wchar_t cls[32] = L"";
    GetWindowThreadProcessId(h, &pid);
    GetClassNameW(h, cls, 32);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || std::wstring(cls) != L"#32770") return TRUE;
    *reinterpret_cast<HWND*>(out) = h;
    return FALSE;
}

static int pick(const wchar_t* dir, const std::wstring& file) {
    wchar_t before[MAX_PATH], after[MAX_PATH];
    GetCurrentDirectoryW(MAX_PATH, before);
    win::MusicPicker p;
    p.start(dir, L"probe", L"music");
    HWND d = nullptr;
    for (int i = 0; i < 100 && !d; ++i) { Sleep(100); EnumWindows(&findDialog, reinterpret_cast<LPARAM>(&d)); }
    if (!d) return fail("dialog");
    Sleep(1500);
    std::printf("topmost %d\n", (GetWindowLongW(d, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    if (file != L"cancel") {
        HWND edit = GetDlgItem(d, 0x47C);  // ファイル名の欄
        if (!edit) return fail("edit");
        SendMessageW(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(file.c_str()));
    }
    PostMessageW(d, WM_COMMAND, file == L"cancel" ? IDCANCEL : IDOK, 0);
    for (int i = 0; i < 100; ++i) {
        Sleep(100);
        if (const auto r = p.take()) {
            GetCurrentDirectoryW(MAX_PATH, after);
            std::printf("failed %d, names %zu, cwd %s, open %d\n", r->failed, r->names.size(), std::wstring(before) == after ? "same" : "CHANGED", p.open());
            for (auto& n : r->names) std::printf("  %s\n", n.c_str());
            return 0;
        }
    }
    return fail("result");
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) return fail("usage");
    if (std::wstring(argv[1]) == L"encode") { (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED); return encode(argv[2], argv[3]); }
    if (std::wstring(argv[1]) == L"pick") return pick(argv[2], argv[3]);
    const auto t0 = std::chrono::steady_clock::now();
    auto* buf = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x10000000, MEM_RESERVE, PAGE_READWRITE));
    VirtualAlloc(buf, 0x10000, MEM_COMMIT, PAGE_READWRITE);
    win::Music m;
    const std::atomic<bool> cancel{false};
    const auto e = win::decodeMusic(argv[2], buf + kBgmPcmAt, 20 * 60 * 44100 * 4, &m, cancel);
    if (e != win::MusicError::None) return fail("decode", static_cast<long>(e));
    VirtualAlloc(buf, kBgmPackExtra + m.bytes, MEM_COMMIT, PAGE_READWRITE);
    const double g = bgmGain(m.rms, m.peak);
    win::applyGain(buf + kBgmPcmAt, m.bytes, g);
    const size_t n = finishBgmPack(buf, "p4u2im_music_0", m.bytes, m.rate, m.channels);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::ofstream(argv[3], std::ios::binary).write(reinterpret_cast<const char*>(buf), static_cast<std::streamsize>(n));
    std::printf("ok %.2f s  %d Hz %d ch  rms %.3f peak %.3f gain %.2f  %zu bytes  %.0f ms\n", static_cast<double>(m.bytes) / m.rate / m.channels / 2, m.rate, m.channels, m.rms, m.peak, g, n, ms);
    return n ? 0 : 1;
}
