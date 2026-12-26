#pragma once
#include <d3d9.h>

namespace p4im::win {

// IDirect3D9(Ex)::CreateDevice(Ex) に割り込み、作られたデバイスの Present / Reset と、テクスチャの UnlockRect に割り込む。
// 方法は「仮想関数表（vtable）の書き換え」。書き換えるのは d3d9.dll 側の表で、ゲームの exe には触れない。
void hookDirect3D9(IDirect3D9* d3d, bool isEx);

}  // namespace p4im::win
