"""P4U2 のメモリから「設定に書くアドレス」を探すための、読むだけの小さな道具（Python 3.11 以上、追加の部品なし）。

Cheat Engine と同じ「値で探して、変化で絞り込む」やり方です。ゲームには一切書き込みません。

使い方（ゲームを起動した状態で、コマンドプロンプトから）
  python p4u2_probe.py attach                      … ゲームを見つけて、exe の先頭アドレスなどを表示
  python p4u2_probe.py scan i32 11000              … 値が 11000 の場所を全部探す（候補を probe_state.json に保存）
  python p4u2_probe.py next eq 9500                … 候補のうち、今 9500 のものだけ残す
  python p4u2_probe.py next changed                … 前回から変わったものだけ（unchanged / inc / dec / gt N / lt N / ne N も可）
  python p4u2_probe.py show 20                     … 候補を 20 件表示（exe の中なら $main+0x... の形も出す）
  python p4u2_probe.py watch "$main+0x123, 0x10" i32 10   … アドレス式の値を 10 秒間、0.2 秒ごとに表示
  python p4u2_probe.py dump 0x1234ABCD 256         … その場所から 256 バイトを 16 進で表示（キャラのデータの並びを見る）

見つけたアドレスが「ヒープ」（exe の外）にあるときは、ゲームを再起動すると場所が変わります。
その場合は Cheat Engine の Pointer scan などで「exe から何回ポインタをたどれば届くか」を探してください（README 参照）。
"""
from __future__ import annotations

import json
import struct
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path

STATE = Path(__file__).with_name("probe_state.json")
MAX_CANDIDATES = 2_000_000

TYPES = {
    "i8": ("<b", 1), "u8": ("<B", 1), "i16": ("<h", 2), "u16": ("<H", 2),
    "i32": ("<i", 4), "u32": ("<I", 4), "i64": ("<q", 8), "u64": ("<Q", 8),
    "f32": ("<f", 4), "f64": ("<d", 8),
}


# ---------------------------------------------------------------- 純粋な部分（テストあり）
def parse_int(s: str) -> int:
    s = s.strip().replace("_", "")
    neg = s.startswith("-")
    if neg or s.startswith("+"):
        s = s[1:]
    v = int(s, 16) if s.lower().startswith("0x") else int(s, 10)
    return -v if neg else v


@dataclass
class AddrExpr:
    module: str = ""          # "" 絶対 / "$main" / "xxx.dll"
    base: int = 0
    offsets: list[int] = field(default_factory=list)

    @staticmethod
    def parse(text: str) -> "AddrExpr":
        parts = [p.strip() for p in text.split(",") if p.strip()]
        if not parts:
            raise ValueError("空のアドレス式です")
        head = parts[0]
        e = AddrExpr()
        if "+" in head:
            mod, off = head.rsplit("+", 1)
            if not mod.strip():
                raise ValueError(f"モジュール名がありません: {text}")
            e.module = mod.strip().lower()
            e.base = parse_int(off)
        else:
            e.base = parse_int(head)
        e.offsets = [parse_int(p) for p in parts[1:]]
        return e


def resolve(e: AddrExpr, read, module_base, ptr_size: int) -> int | None:
    """read(addr, n) -> bytes|None, module_base(name) -> int"""
    addr = 0
    if e.module:
        mb = module_base(e.module)
        if not mb:
            return None
        addr = mb + e.base
    else:
        addr = e.base
    for off in e.offsets:
        raw = read(addr, ptr_size)
        if raw is None or len(raw) != ptr_size:
            return None
        p = int.from_bytes(raw, "little")
        if p == 0:
            return None
        addr = p + off
    return addr


def scan_buffer(buf: bytes, base: int, vtype: str, value, align: int | None = None) -> list[int]:
    fmt, size = TYPES[vtype]
    step = align or (4 if size >= 4 else size)
    out: list[int] = []
    if vtype.startswith("f"):
        for i in range(0, len(buf) - size + 1, step):
            (v,) = struct.unpack_from(fmt, buf, i)
            if v == v and abs(v - float(value)) < 1e-3:   # NaN を除く
                out.append(base + i)
    else:
        needle = struct.pack(fmt, int(value))
        start = 0
        while True:
            i = buf.find(needle, start)
            if i < 0:
                break
            if i % step == 0:
                out.append(base + i)
            start = i + 1
    return out


def keep(cond: str, old, new, arg=None) -> bool:
    if new is None:
        return False
    if cond == "eq":
        return new == arg if not isinstance(new, float) else abs(new - arg) < 1e-3
    if cond == "ne":
        return new != arg
    if cond == "gt":
        return new > arg
    if cond == "lt":
        return new < arg
    if cond == "changed":
        return new != old
    if cond == "unchanged":
        return new == old
    if cond == "inc":
        return old is not None and new > old
    if cond == "dec":
        return old is not None and new < old
    raise ValueError(f"知らない条件です: {cond}")


def describe(addr: int, main_base: int, main_size: int) -> str:
    if main_base <= addr < main_base + main_size:
        return f"$main+0x{addr - main_base:X}"
    return "（exe の外＝ヒープ。再起動で場所が変わります）"


# ---------------------------------------------------------------- Windows の部分
class Process:
    def __init__(self):
        import ctypes
        from ctypes import wintypes as wt
        self.ct = ctypes
        self.wt = wt
        self.k32 = ctypes.WinDLL("kernel32", use_last_error=True)
        self.psapi = ctypes.WinDLL("psapi", use_last_error=True)
        self.pid, self.name = self._find()
        PROCESS_QUERY_INFORMATION, PROCESS_VM_READ = 0x0400, 0x0010
        self.k32.OpenProcess.restype = wt.HANDLE
        self.h = self.k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, self.pid)
        if not self.h:
            raise SystemExit("ゲームのプロセスを開けません（管理者として実行が必要な場合があります）")
        wow = wt.BOOL()
        self.k32.IsWow64Process(self.h, ctypes.byref(wow))
        self.ptr_size = 4 if wow.value else 8
        self.main_base, self.main_size = self._main_module()

    def _find(self):
        ct, wt = self.ct, self.wt
        arr = (wt.DWORD * 4096)()
        needed = wt.DWORD()
        self.psapi.EnumProcesses(arr, ct.sizeof(arr), ct.byref(needed))
        self.k32.OpenProcess.restype = wt.HANDLE
        for pid in arr[: needed.value // 4]:
            h = self.k32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
            if not h:
                continue
            buf = ct.create_unicode_buffer(1024)
            size = wt.DWORD(1024)
            ok = self.k32.QueryFullProcessImageNameW(h, 0, buf, ct.byref(size))
            self.k32.CloseHandle(h)
            if ok and "p4u2" in Path(buf.value).name.lower():
                return pid, Path(buf.value).name
        raise SystemExit("P4U2 のプロセスが見つかりません。ゲームを起動してから実行してください")

    def _main_module(self):
        ct, wt = self.ct, self.wt
        mods = (wt.HMODULE * 1024)()
        needed = wt.DWORD()
        self.psapi.EnumProcessModulesEx(self.h, mods, ct.sizeof(mods), ct.byref(needed), 0x03)

        class MODULEINFO(ct.Structure):
            _fields_ = [("base", ct.c_void_p), ("size", wt.DWORD), ("entry", ct.c_void_p)]

        mi = MODULEINFO()
        self.psapi.GetModuleInformation(self.h, ct.c_void_p(mods[0]), ct.byref(mi), ct.sizeof(mi))
        return mi.base or 0, mi.size

    def module_base(self, name: str) -> int:
        if name == "$main":
            return self.main_base
        ct, wt = self.ct, self.wt
        mods = (wt.HMODULE * 1024)()
        needed = wt.DWORD()
        self.psapi.EnumProcessModulesEx(self.h, mods, ct.sizeof(mods), ct.byref(needed), 0x03)
        for m in mods[: needed.value // ct.sizeof(wt.HMODULE)]:
            buf = ct.create_unicode_buffer(260)
            self.psapi.GetModuleBaseNameW(self.h, ct.c_void_p(m), buf, 260)
            if buf.value.lower() == name:
                return m or 0
        return 0

    def read(self, addr: int, n: int) -> bytes | None:
        ct = self.ct
        buf = ct.create_string_buffer(n)
        got = ct.c_size_t()
        ok = self.k32.ReadProcessMemory(self.h, ct.c_void_p(addr), buf, n, ct.byref(got))
        return buf.raw[: got.value] if ok and got.value == n else None

    def regions(self):
        ct, wt = self.ct, self.wt

        class MBI(ct.Structure):
            _fields_ = [("BaseAddress", ct.c_void_p), ("AllocationBase", ct.c_void_p),
                        ("AllocationProtect", wt.DWORD), ("PartitionId", wt.WORD),
                        ("RegionSize", ct.c_size_t), ("State", wt.DWORD), ("Protect", wt.DWORD),
                        ("Type", wt.DWORD)]

        mbi = MBI()
        addr = 0x10000
        limit = 0x7FFFFFFF if self.ptr_size == 4 else 0x7FFFFFFFFFFF
        readable = {0x02, 0x04, 0x08, 0x20, 0x40, 0x80}
        while addr < limit:
            if not self.k32.VirtualQueryEx(self.h, ct.c_void_p(addr), ct.byref(mbi), ct.sizeof(mbi)):
                break
            base = mbi.BaseAddress or 0
            size = mbi.RegionSize
            if mbi.State == 0x1000 and (mbi.Protect & 0xFF) in readable and not (mbi.Protect & 0x100):
                yield base, size
            addr = base + size


def load_state() -> dict:
    if not STATE.exists():
        raise SystemExit("先に scan を実行してください")
    return json.loads(STATE.read_text(encoding="utf-8"))


def read_value(proc, addr: int, vtype: str):
    fmt, size = TYPES[vtype]
    raw = proc.read(addr, size)
    return None if raw is None else struct.unpack(fmt, raw)[0]


def main(argv: list[str]) -> int:
    if len(argv) < 2 or argv[1] in ("-h", "--help", "help"):
        print(__doc__)
        return 0
    if sys.platform != "win32":
        print("この道具は Windows でゲームと一緒に使います")
        return 1
    cmd = argv[1]
    proc = Process()
    if cmd == "attach":
        print(f"プロセス: {proc.name}（PID {proc.pid}）")
        print(f"{'32' if proc.ptr_size == 4 else '64'} ビット / exe の先頭 0x{proc.main_base:X} / 大きさ 0x{proc.main_size:X}")
        print("64 ビットなら build.bat を、32 ビットなら build.bat x86 を使ってください")
        return 0
    if cmd == "scan":
        vtype, value = argv[2], (float(argv[3]) if argv[2].startswith("f") else parse_int(argv[3]))
        found: list[int] = []
        for base, size in proc.regions():
            for off in range(0, size, 0x100000):
                n = min(0x100000, size - off)
                buf = proc.read(base + off, n)
                if buf:
                    found += scan_buffer(buf, base + off, vtype, value)
            if len(found) > MAX_CANDIDATES:
                print(f"候補が多すぎます（{MAX_CANDIDATES} 件超）。もっと珍しい値で探してください")
                return 1
        vals = {str(a): value for a in found}
        STATE.write_text(json.dumps({"type": vtype, "values": vals}), encoding="utf-8")
        print(f"{len(found)} 件見つかりました")
        return 0
    if cmd == "next":
        st = load_state()
        vtype = st["type"]
        cond = argv[2]
        arg = None
        if len(argv) > 3:
            arg = float(argv[3]) if vtype.startswith("f") else parse_int(argv[3])
        new_vals = {}
        for a, old in st["values"].items():
            v = read_value(proc, int(a), vtype)
            if keep(cond, old, v, arg):
                new_vals[a] = v
        st["values"] = new_vals
        STATE.write_text(json.dumps(st), encoding="utf-8")
        print(f"残り {len(new_vals)} 件")
        return 0
    if cmd == "show":
        st = load_state()
        n = int(argv[2]) if len(argv) > 2 else 20
        for a in list(st["values"])[:n]:
            addr = int(a)
            print(f"0x{addr:X}  値 {read_value(proc, addr, st['type'])}  {describe(addr, proc.main_base, proc.main_size)}")
        return 0
    if cmd == "watch":
        e = AddrExpr.parse(argv[2])
        vtype = argv[3] if len(argv) > 3 else "i32"
        secs = float(argv[4]) if len(argv) > 4 else 10
        end = time.time() + secs
        last = object()
        while time.time() < end:
            addr = resolve(e, proc.read, proc.module_base, proc.ptr_size)
            v = None if addr is None else read_value(proc, addr, vtype)
            if v != last:
                print(f"{time.strftime('%H:%M:%S')}  {v}")
                last = v
            time.sleep(0.2)
        return 0
    if cmd == "dump":
        addr = parse_int(argv[2])
        n = parse_int(argv[3]) if len(argv) > 3 else 256
        raw = proc.read(addr, n)
        if raw is None:
            print("読めません")
            return 1
        for i in range(0, len(raw), 16):
            row = raw[i:i + 16]
            ints = " ".join(f"{x:>11}" for x in struct.unpack_from(f"<{len(row) // 4}i", row)) if len(row) >= 4 else ""
            print(f"+0x{i:04X}  {row.hex(' ')}  | {ints}")
        return 0
    print(f"知らないコマンドです: {cmd}")
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
