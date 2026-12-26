// 読み直さずに BGM を変える。ゲームが曲を読み込んで鳴らすときと同じ関数を、同じ順番・同じスレッドで呼ぶ。
// トレーニングだけで使う（呼ぶ側が確かめる）。ゲームの版が違うときや、一度でも失敗したときは使わない。
#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace p4im::win {

class Jukebox {
public:
    bool ready();                     // 使えるか（最初の 1 回だけ、関数の先頭が想定どおりかを調べる）
    bool busy() const { return handle_ >= 0 || work_; }
    bool start(int id, std::string* error);
    bool startFile(int id, const std::filesystem::path& file, std::string* error);  // 使う人の曲。別のスレッドで読む
    const std::string& problem() const { return problem_; }                         // Failed の理由（分かるときだけ）
    enum class Result { None, Done, Failed };
    // 毎フレーム。allowed が false なら、読み込みが終わっても鳴らさずに片付ける
    Result tick(bool allowed);
    int id() const { return id_; }

private:
    struct Work;
    uint8_t* buffer(int i);
    std::shared_ptr<Work> work_;
    std::string problem_;
    bool checked_ = false, ok_ = false;
    void* buf_[2] = {};               // 今鳴っている曲と、これから読む曲の置き場。解放しない（ゲームが見ているため）
    int use_ = 0, handle_ = -1, id_ = -1, wait_ = 0;
};

}  // namespace p4im::win
