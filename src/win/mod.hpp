#pragma once
#include <d3d9.h>

#include <memory>
#include <string>

namespace p4im::win {

class Mod {
public:
    static Mod& instance();

    void loadSettings(const std::wstring& gameDir);  // 起動時（d3d9 を読む前）に 1 回
    std::wstring chainD3d9() const;

    void onDeviceCreated(IDirect3DDevice9* dev);
    void onDeviceLost();
    void onDeviceReset(IDirect3DDevice9* dev);
    void onPresent(IDirect3DDevice9* dev);
    void onPresented();  // ゲームの画面への表示が終わったあと（かかった時間を測る）
    // ゲームがカットイン用の色の表（256 x 1 の絵）を作り終えて、画面用の絵に写す前。ここで自作カラーに直す
    void onCutinPalette(IDirect3DTexture9* tex);
    // 垂直同期の設定を反映する（デバイスを作る前とリセットの前に呼ぶ）
    void adjustPresent(D3DPRESENT_PARAMETERS* pp) const;

    struct Impl;

private:
    Mod();
    std::unique_ptr<Impl> d_;
};

}  // namespace p4im::win
