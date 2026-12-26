"""キャラ変更メニューのプレビュー用データ p4u2im_preview.dat を作る。

使い方: python make_preview.py <復号済みの data フォルダ> <出力ファイル>
  要るもの: etc/chsldotv.pac（キャラ選択のドット絵と色）、etc/charselectm_jpn.pac（ステージの絵）
  どちらも自分のゲームの asset フォルダのファイルを復号したもの。できたファイルはゲームの絵を含むので配らないこと。

ファイルの形（すべてリトルエンディアン）
  "P4PV" u32 版=1  u32 キャラ数  u32 ステージ数
  キャラごと: 絵 3 枚（素顔・メガネ・ペルソナ。u16 幅 u16 高さ + 幅x高さ バイトの色番号。0 = 透明、幅 0 = なし）
             u8 個数 + メガネの色番号、u8 個数 + シャドウタイプで替わる色番号
             色 32 組 x 256 x BGRA（体）、同（ペルソナ）
  ステージごと: u16 番号 u16 幅 u16 高さ + 幅x高さ x BGRA
"""
import struct
import sys

CHARA = "bc yo ce yu ka ku na mi ak ag el la ls yk ju nb no ri am ad nx mr".split()  # ゲームのキャラ番号順
# メガネの色として差し替わる番号（ゲームが読み込んでいる表の値。天田は後ろの 8 個がコロマルの分）
GLASSES = [
    [45, 46, 47, 71], [44, 45, 46, 67, 68], [48, 49, 50, 51], [43, 44, 45, 67, 68, 69, 70, 71, 72],
    [44, 45, 46, 47, 69, 70, 71, 72, 73, 74, 75], [42, 43, 44, 45], [45, 46, 47, 65, 66], [44, 45, 46, 47, 69, 70],
    [48, 49, 50, 51, 52, 53, 75, 76], [53, 54, 55, 56, 57, 58], [46, 47, 82, 86], [64, 65, 66, 67, 88, 89],
    [64, 65, 66, 67, 88, 89], [69, 70, 71], [74, 75, 76, 77, 78], [75, 76, 77, 78, 79], [75, 76, 77, 78, 79],
    [61, 62, 63, 64, 85, 86], [53, 54, 55, 182, 183, 184, 185, 186, 187, 188, 189], [43, 44, 45],
    [39, 40, 41, 42, 67, 68, 69, 70], [47, 48, 49]]
# シャドウタイプのとき 31 番の組から差し替わる番号（exe の $main+0x56B410）
SHADOW = [
    [40, 41, 42], [39, 40, 41], [44, 45, 46], [38, 39, 40], [41, 42, 67], [34, 35, 36, 238, 239], [40, 41, 42],
    [39, 40, 41], [44, 45, 71], [39, 40, 41], [], [43, 44, 45], [], [46, 47, 48], [41, 42, 43], [], [], [47, 48, 49],
    [45, 46, 47], [], [], []]
STAGES = {
    12: "riverbed", 13: "tartaros", 14: "town", 15: "foodcourt", 16: "astro", 17: "gate_3", 18: "corridor_2",
    20: "entrance", 21: "street", 22: "musicroom", 23: "corridor", 24: "classroom", 25: "gym", 26: "gate01",
    27: "gate02", 28: "boss01", 30: "boss02", 31: "street_2", 32: "boss_3_a", 33: "boss_3_b", 34: "gym_p4u2_b"}


def fpac(b):
    data, _, count, _, name_len = struct.unpack_from("<5I", b, 4)
    entry = (data - 0x20) // count
    out = {}
    for i in range(count):
        e = 0x20 + i * entry
        name = b[e:e + name_len].split(b"\0")[0].decode("cp932")
        _, off, size = struct.unpack_from("<3I", b, e + name_len)
        out[name] = b[data + off:data + off + size]
    return out


def hip(x):
    """(幅, 高さ, 画素)。色番号の絵なら 1 バイト、そうでなければ BGRA"""
    assert x[:4] == b"HIP\0"
    _, _, colors, w, h, _, extra = struct.unpack_from("<7I", x, 4)
    o = 0x20
    if extra:
        w, h = struct.unpack_from("<2I", x, o)
        o += extra
    step = 1 if colors else 4
    o += colors * 4
    out = bytearray()
    for i in range(o, len(x) - step, step + 1):
        out += x[i:i + step] * x[i + step]
    out = out[:w * h * step]
    assert len(out) == w * h * step, "絵の大きさが合わない"
    return w, h, bytes(out)


def index_image(x):
    if x is None:
        return struct.pack("<2H", 0, 0)
    w, h, px = hip(x)
    return struct.pack("<2H", w, h) + px


def stage_image(num, x):
    w, h, px = hip(x)
    rows = [y for y in range(h) if any(px[y * w * 4 + 3:(y + 1) * w * 4:4])]
    top, bottom = rows[0] + 2, rows[-1] - 1  # 外側の枠線は落とす
    left, right = 2, w - 2
    body = b"".join(px[(y * w + left) * 4:(y * w + right) * 4] for y in range(top, bottom))
    return struct.pack("<3H", num, right - left, bottom - top) + body


def main():
    src, dst = sys.argv[1], sys.argv[2]
    dots = fpac(open(src + "/etc/chsldotv.pac", "rb").read())
    out = bytearray(b"P4PV" + struct.pack("<3I", 1, len(CHARA), len(STAGES)))
    for i, c in enumerate(CHARA):
        p = fpac(dots["CHSLDot%s.pac" % c])
        act, meg, pal = fpac(p["act.pac"]), fpac(p["megane.pac"]), fpac(p["pal.pac"])
        body = sorted(meg)[0]
        persona = sorted(n for n in act if n[:4] != body[:4])
        imgs = [act[body], meg[body], act[persona[0]] if persona else None]
        assert hip(imgs[0])[:2] == hip(imgs[1])[:2]
        for x in imgs:
            out += index_image(x)
        for t in (GLASSES[i], SHADOW[i]):
            out += bytes([len(t)]) + bytes(t)
        for kind in (0, 1):
            for col in range(32):
                h = pal["%s%02d_%02d.hpl" % (c, col, kind)]
                assert h[:4] == b"HPAL" and len(h) == 0x420
                out += h[0x20:]
        print(c, "体", hip(imgs[0])[:2], "ペルソナ", hip(imgs[2])[:2] if imgs[2] else "なし")
    sel = fpac(fpac(open(src + "/etc/charselectm_jpn.pac", "rb").read())["m_fullimg.pac"])
    for num, name in STAGES.items():
        out += stage_image(num, sel["stg_%s.hip" % name])
    open(dst, "wb").write(out)
    print(dst, len(out), "バイト")


if __name__ == "__main__":
    main()
