// 使う人の曲（mp3・m4a・wav など）を、Windows 標準の Media Foundation で 16 ビットの音にする。
#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace p4im::win {

struct Music { uint32_t bytes = 0; int rate = 0, channels = 0; double rms = 0, peak = 0; };
enum class MusicError { None, Unsupported, TooLong, NoMemory, Cancelled };

// dst（VirtualAlloc で場所だけ予約したもの。使う分だけ自分で確保する）に書く。時間がかかるので別のスレッドで呼ぶ
MusicError decodeMusic(const wchar_t* path, uint8_t* dst, size_t capacity, Music* out, const std::atomic<bool>& cancel);
void applyGain(uint8_t* pcm, size_t bytes, double gain);

}  // namespace p4im::win
