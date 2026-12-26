// settings.ini に書いたアドレス・オフセットに従って、ゲームの状態を 1 フレームぶん読む。
// P4U2 Steam 版の内部構造（キャラのデータの並び・モードの値など）は公開情報が見つからなかったため、
// 値はすべて設定ファイルで与えます。未設定の項目は「読めない」として扱い、機能を止めます。
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "config.hpp"
#include "frame_meter.hpp"
#include "hitbox.hpp"
#include "mode_gate.hpp"

namespace p4im {

// オブジェクト内のフィールド。"0x1A0:i32"、"0x2C0:u32&0x10"（ビット）、"0x2C4:i32==5"、"0x2C4:i32!=0"
struct FieldSpec {
    enum class Op { Value, Mask, Eq, Ne, Gt, Lt };
    bool valid = false;
    int64_t offset = 0;
    ValueType type = ValueType::I32;
    Op op = Op::Value;
    int64_t operand = 0;

    static FieldSpec parse(const std::string& s);
    std::optional<double> read(const IMemory& m, uint64_t base) const;
    std::optional<bool> test(const IMemory& m, uint64_t base) const;  // Value のときは「0 以外」
};

// グローバルな値（アドレス式 + 型）
struct GlobalValue {
    AddrExpr addr;
    ValueType type = ValueType::I32;
    bool configured() const { return addr.valid; }
    std::optional<double> read(const IMemory& m) const;
};

struct BoxLayout {
    bool configured = false;
    FieldSpec hurtPtr, hurtCount, hitPtr, hitCount;  // ポインタのフィールド・個数のフィールド
    bool indirect = false;  // 配列の中身が「判定へのポインタ」なら true
    int64_t stride = 0x14;
    FieldSpec x, y, w, h;   // 判定 1 個の中のフィールド（判定の先頭から）
    int maxBoxes = 64;
};

struct PlayerLayout {
    AddrExpr p1, p2;  // キャラのデータの先頭
    FieldSpec posX, posY, facing, hp;
    int64_t facingRightValue = 0;  // facing がこの値なら右向き
    FieldSpec actionable, hitstun, blockstun;
    std::vector<FieldSpec> invuln, invulnThrow, invulnPoint;  // どれか 1 つでも成り立てば、その種類の無敵
};

// 押し合い判定（投げが届くかもこれで決まる）と投げ間合い。長さは世界の単位
struct PushLayout {
    FieldSpec width, up, down, front;  // 幅・原点から上・下・前に足す分
    FieldSpec low, crouch, wide;       // 成り立つと 高さ 1/4・高さ 8 割・幅 2 倍（この順に調べて 1 つだけ）
    FieldSpec throwRange;              // 0 以上なら、押し合い判定どうしの距離がこれ以下のときだけ当たる技（位置と同じ単位）
    bool configured() const { return width.valid && up.valid; }
};

// コンボの補正
struct ComboLayout {
    FieldSpec points;       // 食らっている側の補正の累積
    AddrExpr rate, stun;    // 補正率（%）・のけぞりが短くなるフレーム数の表（i32 が entries 個）
    FieldSpec charRate;     // 攻撃する側のキャラ固有のコンボレート（%。コンボの 2 発目から掛かる）
    FieldSpec awake;        // 食らう側が覚醒中か
    double awakeRate = 0;   // 覚醒中の相手に与えるダメージ（%。0 = 出さない）
    AddrExpr shadow;        // 1P のキャラの印（2P は shadowStride だけ後ろ）
    int64_t shadowStride = 0x28, shadowMask = 4;
    double shadowRate = 0;  // シャドウタイプが与えるダメージ（%。0 = 出さない）
    int entries = 39;
    int step = 100;         // 累積をこれで割って表を引く
    bool configured() const { return points.valid && rate.valid; }
};

struct ComboInfo {
    int points = 0;
    int rate = 100;   // 次に当たる攻撃の補正率（%）
    int stun = 0;     // のけぞりが短くなるフレーム数
};

struct EntityLayout {
    bool configured = false;
    AddrExpr list;  // ポインタの配列の先頭
    int count = 0;  // 配列の長さ（固定）
    FieldSpec active;  // 使われているオブジェクトの印（空なら全部読む）。例 "0x14:u32&0x1"
    FieldSpec owner;   // 持ち主のキャラのデータへのポインタ（例 "0x280:u64"）。飛び道具の攻撃判定を持ち主の「攻撃判定が出ている」に数える
};

struct CameraLayout {
    GlobalValue x, y, zoom;
    bool zoomInverse = false;  // 値が「カメラの距離」（大きいほど引き）なら true。ズーム = 1 / 値
    bool configured() const { return x.configured() && zoom.configured(); }
};

struct GameLayout {
    GlobalValue mode;
    GlobalValue onlineFlag;
    GlobalValue frameCounter;
    PlayerLayout players;
    BoxLayout boxes;
    EntityLayout entities;
    CameraLayout camera;
    PushLayout push;
    ComboLayout combo;

    static GameLayout fromIni(const Ini& ini, std::vector<std::string>* warnings);
};

struct PlayerState {
    bool valid = false;
    uint64_t base = 0;
    CharSnapshot snap;
    std::optional<int64_t> hp;
    PlayerFrame frame;
    bool frameFlagsKnown = false;  // actionable を読めたか
    std::optional<ComboInfo> combo;
    std::optional<int> comboRate;  // このキャラが攻撃するときのコンボレート（%）
    bool awake = false;            // 覚醒中
    bool shadow = false;           // シャドウタイプ
};

struct GameFrame {
    std::optional<int64_t> modeRaw;
    bool onlineFlagConfigured = false;
    std::optional<int64_t> onlineFlag;
    std::optional<int64_t> frameCounter;
    PlayerState players[2];
    std::vector<CharSnapshot> entities;
    std::optional<Camera> camera;
};

class GameReader {
public:
    explicit GameReader(GameLayout layout) : L_(std::move(layout)) {}
    // readBoxes=false のときは判定を読まない（オンライン中は読みもしない）
    GameFrame read(const IMemory& mem, bool readBoxes) const;
    const GameLayout& layout() const { return L_; }

private:
    std::vector<Box> readBoxList(const IMemory& mem, uint64_t base, const FieldSpec& ptr,
                                 const FieldSpec& count, BoxKind kind) const;
    void addPushBoxes(const IMemory& mem, PlayerState& ps) const;
    std::optional<ComboInfo> readCombo(const IMemory& mem, uint64_t base) const;
    PlayerState readPlayer(const IMemory& mem, const AddrExpr& where, bool readBoxes) const;
    GameLayout L_;
};

// ---- ゲームのメモリへの書き込み（使ってよい場面かは Permissions で決める） ----
class IMemoryWriter {
public:
    virtual ~IMemoryWriter() = default;
    virtual bool write(uint64_t addr, const void* data, size_t n) = 0;
    // 大きな範囲をまとめて書く（既定は 64 バイトごとに write する）
    virtual bool writeBulk(uint64_t addr, const void* data, size_t n);
    // 書ける範囲か（まとめて書く前の確認）
    virtual bool writable(uint64_t, size_t) const { return true; }
};

}  // namespace p4im
