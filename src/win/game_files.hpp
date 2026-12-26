// ゲームのファイルを、ゲーム自身の読み込みの関数で読む（中身の復号もゲームがする）。
// ゲームの版が違うとき（関数の先頭が想定と違うとき）は使わない。
#pragma once
#include <cstdint>

namespace p4im::win {

constexpr int kFileBuffer = 0x1400000;  // 置き場の大きさ。ゲームのギャラリーと同じ 20MB

struct GameFn { uint32_t rva; uint8_t head[8]; };  // 場所（先頭からの距離）と、想定する先頭の 8 バイト
uint8_t* gameBase();
bool matches(const GameFn& f);
template <typename T>
T gameFn(const GameFn& f) { return reinterpret_cast<T>(gameBase() + f.rva); }

bool fileLoaderReady();                                       // 使える版か
bool beginLoad(void* dst, const char* path, int* handle);     // dst は kFileBuffer の大きさ。ほかの読み込みの途中なら false
int loadState(int handle, void* dst);                         // 0 = 読み込み中、1 = 終わった、-1 = 読み込みの枠が自分のものではなくなった
bool endLoad(int* handle);                                    // 枠を返す

}  // namespace p4im::win
