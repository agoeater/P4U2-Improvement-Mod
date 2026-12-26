// 取り込んだ曲を、ゲームの曲のファイル（.pac）と同じ形に組み立てる。
//   FPAC（入れ物）の中に、.xwb（音の本体。XACT の Wave Bank）と .xsb（鳴らし方。Sound Bank）が 1 つずつ。
// ゲーム自身が鳴らすので、ゲームの音量の設定が効き、曲が変わるときも普段どおりに止まる。
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace p4im {

constexpr size_t kBgmPcmAt = 300;         // dst の中で、音の本体（16 ビット PCM）を置く場所
constexpr size_t kBgmPackExtra = 1024;    // 音の本体のほかに要る大きさ

// dst + kBgmPcmAt に音を置いてから呼ぶ。dst は kBgmPackExtra + pcmBytes 以上。name は 24 文字まで。全体の大きさを返す（作れなければ 0）
size_t finishBgmPack(uint8_t* dst, const std::string& name, uint32_t pcmBytes, int rate, int channels);

// ゲームの曲と大きさをそろえる倍率。rms・peak は 0〜1。割れる手前までしか上げない
double bgmGain(double rms, double peak);

}  // namespace p4im
