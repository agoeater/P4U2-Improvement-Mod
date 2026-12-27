// オンライン対戦の戦績（段位・ネットワークカラー・PSR）と回線の数値。
// ゲームが自分のために持っている値を読んで、自分の画面に出し、試合ごとに記録するだけ。何も書き込まず、通信もしない。
// 相手は、ゲームが対戦カードに出している段位・カラー・PSR・キャラだけを読む（名前や ID は読まない・残さない）。
#pragma once
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "config.hpp"
#include "net_meter.hpp"
#include "train_set.hpp"
#include "ui_model.hpp"

namespace p4im {

constexpr int kNetChars = 37;             // 通信用のキャラ番号の数（0〜21 = ふつうのキャラ、22〜36 = シャドウタイプ）
std::string netCharName(int id);          // 知らない番号は "？"
const char* skillRankName(int rank);      // 0 = 初級 … 25 = 神
struct NetColor { const char* name;  // 日本語（訳を引くキー）
                  uint32_t argb; };
const char* netColorName(int color);      // 今の言語で
const NetColor& netColor(int color);      // 1 = 赤（一番上）… 7 = 水色。0 = まだ決まっていない（白）

// 段位。勝つと ups、負けると downs が増え、続けて段位ごとの数に届くと上がる・下がる（ゲームの計算と同じ）。
// 段位が離れた相手との試合は数えられないことがある
struct RankState { int rank = 0, ups = 0, downs = 0; };
RankState rankAfter(RankState s, int oppRank, bool win);
int winsToPromote(const RankState& s);    // あと何連勝で昇段か（-1 = これ以上ない）
int lossesToDemote(const RankState& s);   // あと何連敗で降段か（-1 = 降段しない）
double rankScore(const RankState& s);     // グラフの高さ。段位 + 昇段・降段までの進み具合（-1〜+1 の間）

// カラー。同じ色の相手に勝つと +1、負けると -1。50 から始まり、60 で上の色、40 で下の色になる。
// games = 数えた試合数（255 で止まる）。30 戦までは、ゲームの画面では色が決まっていない扱い
constexpr int kColorGames = 30;
struct ColorState { int color = 4, point = 50, games = 0; };
ColorState colorAfter(ColorState c, int oppColor, bool win);
int colorScore(const ColorState& c);      // 全部の色を通した高さ（水色の下の端 -10 〜 赤の上の端 70）

struct OnlineConfig {
    AddrExpr data;     // 自分の戦績
    AddrExpr session;  // 部屋の情報（自分と相手の番号・段位など）
    AddrExpr match;    // 対戦の状態
    AddrExpr rankState;     // ランクマッチのエントリーの状態（0 = していない、1 = 待っている、3 = 取り消したあと）
    AddrExpr trainSetting;  // オンラインのトレーニングの「キャラクター個別設定」（0 通常、1 有効、2 1P だけ、3 2P だけ）
    AddrExpr ping;     // ゲームが 3 秒ごとに更新する ping とロールバック
    AddrExpr pending;  // 相手の入力がまだ届いていないフレームの一覧（ロールバックの量を毎フレーム数える）
    bool log = true;   // 試合ごとの記録を残すか（書くのは Windows 側）
    bool perfLog = true;  // カクつきの記録（p4u2im_perf.csv）を残すか
    AddrExpr scene;    // 今の場面の番号（計測用の記録に使う）
    bool flow = false; // 計測用: 試合と試合の間の場面と時間を残すか（flow_log.hpp）
    enum class ShareMode { Off, Color, All };
    ShareMode share = ShareMode::All;  // 同じ mod を入れている相手とカラー・曲を送り合うか
    bool cardSkip = false;  // 対戦カードを飛ばすか。2 人部屋のプレイヤーマッチで、相手も同じ mod でオンにしているときだけ
    int inputDelay = 0;     // 入力遅延（0 = ゲームのまま、7 = 0 フレーム）。使う条件と持ち方は net_delay.hpp
    bool rematch = false;   // 試合のあとに再戦を選べるようにするか。使う条件は rematch.hpp
    bool trainSet = false;  // オンラインのトレーニングの個別設定の値を選ぶか。使う条件は train_set.hpp
    TrainValues trainValues = trainNone();
    bool joinNotice = true;  // 対戦中に誰かが部屋へ入ってきたら知らせるか（プレイヤーマッチだけ。join_notice.hpp）
    bool autoLogin = false;  // 起動したあと、メインメニューで自動でログインするか（auto_login.hpp）
    bool rankEntry = false;  // 自動ログインのあと、ランクマッチに自動でエントリーするか（rank_entry.hpp）
    std::string rankPick;    // エントリーする内容（mod が書く）
    bool roomMods = true;    // 部屋で、同じ mod を入れている人を見分けるか（プレイヤーマッチだけ。room_mods.hpp）
    int bgm = -1;      // オンラインの対戦で鳴らす曲（-1 = ゲームのまま）
    std::string bgmFile;  // 取り込んだ曲を選んだときの名前（こちらは相手に送らない）
    bool graph = true; // 対戦中の右下のグラフを出すか
    bool enabled = true;  // ゲームの版が想定と違うときは mod が false にする
    bool configured() const { return enabled && data.valid && session.valid && match.valid; }
    static OnlineConfig fromIni(const Ini& ini, std::vector<std::string>* warnings);
};

// 1 試合の記録。分からない値は -1
struct MatchRecord {
    enum class Kind { Ranked, Player, Other };
    enum class Result { Win, Lose, Draw };
    std::string time;                     // "2026-12-26 12:34:56"
    Kind kind = Kind::Ranked;
    Result result = Result::Win;
    int me = -1, opp = -1;                // キャラ
    RankState rank0, rank1;               // 試合の前と後
    ColorState color0, color1;
    int psr0 = -1, psr1 = -1;             // 使ったキャラの PSR
    int oppRank = -1, oppColor = -1, oppPsr = -1;
    double ping = -1, rollback = -1;      // 平均
};
std::string matchCsvHeader();
std::string matchCsvLine(const MatchRecord& m);
std::optional<MatchRecord> parseMatchCsv(const std::string& line);

// 画面の右下に出す戦績（文と、グラフの点）
struct OnlineCard {
    struct Point { double y = 0; uint32_t argb = 0xFFFFFFFF; };
    std::string rank, rankSub, color, colorSub, foot;
    uint32_t colorArgb = 0xFFFFFFFF;
    std::vector<Point> ranks, colors;    // 古い順。最後が今
    struct Tick { double y = 0; const char* name = ""; uint32_t argb = 0; };
    struct Scale { double lo = 0, hi = 1; std::vector<Tick> ticks; };  // グラフの縦の範囲と目盛り（今・すぐ上・すぐ下が先頭）
    Scale rankScale, colorScale;
    std::vector<UiRow> recent;           // 新しい順
};

class OnlineInfo {
public:
    explicit OnlineInfo(OnlineConfig cfg) : cfg_(std::move(cfg)) {}
    void tick(const IMemory& mem, double now, NetMeter& net, double sampleHz);
    // 今の対戦の、両者の Steam の番号と自分の側。共有の送り先に使うだけで、表示も保存もしない。wanted = false なら読まない
    struct Link { uint64_t self = 0, other = 0; int side = 0; };
    void wantLink(bool w) { wantLink_ = w; }
    const Link& link() const { return link_; }
    void setClock(std::string t) { clock_ = std::move(t); }  // 今の日時（記録に使う）
    const std::string& clock() const { return clock_; }
    void loadLog(const std::string& csv);
    std::vector<MatchRecord> takeMatches() { return std::exchange(fresh_, {}); }  // まだ保存していない記録

    bool battle() const { return battle_; }         // オンラインの対戦中（観戦は含まない）
    bool duel() const { return battle_ && duel_; }  // 2 人だけの部屋のプレイヤーマッチ
    bool training() const { return battle_ && training_; }  // オンラインのトレーニング
    bool playerMatch() const { return battle_ && player_; }  // プレイヤーマッチの対戦中
    bool connected() const { return connected_; }   // 観戦も含む。安全ゲートの「オンラインの証拠」に使う
    int roomMembers(const IMemory& mem) const;      // 部屋にいる人数（自分も含む）。読めなければ 0
    bool loaded() const { return !data_.empty(); }  // 自分の戦績が読めている
    const std::vector<MatchRecord>& log() const { return log_; }
    void addPanelRows(UiWindow& w, const NetMeter& net) const;  // 対戦中に左上のパネルへ足す行
    OnlineCard card() const;

private:
    struct Player { bool valid = false; int rank = -1, color = 0, psr = -1, chara = -1; };  // rank・psr の -1 = まだ分からない
    using Data = std::vector<uint8_t>;  // 自分の戦績の写し
    void readBattle(const IMemory& mem, double now, NetMeter& net, double sampleHz);
    void readData(const IMemory& mem, const NetMeter& net);
    void compare(const Data& a, const Data& b, const NetMeter& net);
    int shownChar() const;

    OnlineConfig cfg_;
    std::string clock_;
    Link link_;
    bool wantLink_ = false;
    bool battle_ = false, connected_ = false, ranked_ = false, player_ = false, duel_ = false, training_ = false;
    bool fought_ = false;               // 前の記録のあとに対戦した（読み込みなどで値が変わっただけのときは記録しない）
    int result_ = -1;                   // 今（直前）の試合の結果。0 = 勝ち、1 = 負け、2 = ほか
    Player opp_;                        // 今（直前）の相手
    std::optional<int> ping_;
    double rbSum_ = 0, rbPeak_ = 0, nextSample_ = -1e9, nextData_ = -1e9;
    int rbCount_ = 0;
    Data data_, next_;                  // next_ = 変わったばかりの値（続けて 2 回同じなら確定。書きかけを拾わない）
    int lastChar_ = -1;                 // 直前の試合で使ったキャラ
    std::vector<MatchRecord> log_, fresh_;
};

}  // namespace p4im
