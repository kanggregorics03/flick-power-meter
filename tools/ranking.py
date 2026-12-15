"""
딱밤 측정기 PC 랭킹 화면

키트: SW3 = RUN, 그냥 리셋 (측정 모드). 결과가 나올 때마다 '@RESULT,...' 한 줄을 보낸다.
PC  : python tools/ranking.py              (COM5, 38400bps)
      python tools/ranking.py --demo       (키트 없이 가짜 결과로 화면 확인)
      python tools/ranking.py --selftest   (화면 없이 해석·랭킹 계산 점검)

- 혼자 도전: '도전자' 칸에 이름을 적고 키트에서 SW1 → 결과가 그 이름으로 기록됨
- 2인 대전: 'P1', 'P2' 칸에 이름을 적고 키트 대기 화면에서 SW2 짧게
- 기록은 data/ranking.csv 에 쌓이고, 다시 켜도 유지됨
- 랭킹 탭: 최고 점수 TOP 10 (사람마다 최고 기록 1개) / 100점 맞추기 (100에 가장 가까운 기록)

tkinter는 Windows용 Python에 기본으로 들어 있다. pyserial이 없으면 PlatformIO에
딸린 것을 빌려 쓴다 (없으면: pip install pyserial).
"""
import argparse
import csv
import datetime as dt
import os
import queue
import random
import sys
import threading
import time

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data")
CSV_PATH = os.path.join(ROOT, "ranking.csv")
FIELDS = ["time", "name", "mode", "player", "round", "score", "grade", "angle", "peak_dps"]

GRADE_MSG = {1: "모기 물림", 2: "살짝 톡", 3: "제대로 딱!", 4: "아야! 아프다", 5: "이마에 혹 남"}
TARGET = 100           # 100점 맞추기


# ------------------------------------------------------------------ 기록·해석 (화면과 무관)
class Model:
    def __init__(self, path=CSV_PATH):
        self.path = path
        self.records = []
        self.state = "연결 대기"
        self.kit_best = None
        self.last = None                 # 마지막 결과 dict
        self.names = {"solo": "", "p1": "", "p2": ""}
        self.battle = None               # {"names": [..], "rounds": [[...],[...]], "tot": [..], "turn": (p, r), "winner": None}
        self.load()

    # 저장
    def load(self):
        self.records = []
        if os.path.exists(self.path):
            with open(self.path, encoding="utf-8-sig") as f:
                for r in csv.DictReader(f):
                    try:
                        r["score"] = int(r["score"])
                        r["grade"] = int(r["grade"])
                        self.records.append(r)
                    except (KeyError, ValueError):
                        pass

    def append(self, rec):
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        new = not os.path.exists(self.path)
        with open(self.path, "a", newline="", encoding="utf-8-sig") as f:
            w = csv.DictWriter(f, fieldnames=FIELDS)
            if new:
                w.writeheader()
            w.writerow({k: rec[k] for k in FIELDS})
        self.records.append(rec)

    def reset(self):
        if os.path.exists(self.path):
            bak = self.path.replace(".csv", dt.datetime.now().strftime("_%Y%m%d_%H%M%S.bak.csv"))
            os.replace(self.path, bak)
        self.records = []

    # 랭킹
    def top_scores(self, n=10):
        best = {}
        for r in self.records:
            k = r["name"]
            if k not in best or r["score"] > best[k]["score"]:
                best[k] = r
        tries = {}
        for r in self.records:
            tries[r["name"]] = tries.get(r["name"], 0) + 1
        out = sorted(best.values(), key=lambda r: (-r["score"], r["time"]))[:n]
        return [(r["name"], r["score"], r["grade"], tries[r["name"]], r["time"]) for r in out]

    def closest(self, n=10, target=TARGET):
        best = {}
        for r in self.records:
            k = r["name"]
            d = abs(r["score"] - target)
            if k not in best or d < abs(best[k]["score"] - target):
                best[k] = r
        out = sorted(best.values(), key=lambda r: (abs(r["score"] - target), r["time"]))[:n]
        return [(r["name"], r["score"], abs(r["score"] - target), r["time"]) for r in out]

    # 키트가 보낸 한 줄 처리. 화면을 다시 그려야 하면 True
    def handle(self, line):
        line = line.strip()
        if not line.startswith("@"):
            return False
        p = line[1:].split(",")
        kind = p[0]
        if kind == "STATE":
            if p[1] == "IDLE":
                self.state = "대기 중 — 키트에서 SW1(혼자) / SW2(2인 대전)"
            elif p[1] == "COUNTDOWN":
                who = self.turn_name() if self.battle and not self.battle["winner_set"] else ""
                self.state = "%s준비… %s" % (who + " " if who else "", p[2] if len(p) > 2 else "")
            elif p[1] == "MEASURE":
                self.state = "지금 때리세요!"
            return True
        if kind == "BEST":
            self.kit_best = int(p[1])
            return True
        if kind == "BATTLE":
            if p[1] == "START":
                self.battle = {"names": [self.names["p1"] or "P1", self.names["p2"] or "P2"],
                               "rounds": [[None] * 3, [None] * 3], "tot": [0, 0],
                               "turn": (1, 1), "winner": None, "winner_set": False}
                self.state = "2인 대전 시작"
            elif p[1] == "TURN" and self.battle:
                pl, rd = int(p[2]), int(p[3])
                self.battle["turn"] = (pl, rd)
                self.battle["tot"] = [int(p[4]), int(p[5])]
                self.state = "%s 차례 (%d/3) — 키트에서 SW1" % (self.battle["names"][pl - 1], rd)
            elif p[1] == "END" and self.battle:
                self.battle["tot"] = [int(p[2]), int(p[3])]
                w = int(p[4])
                self.battle["winner"] = w
                self.battle["winner_set"] = True
                self.state = ("%s 승리!" % self.battle["names"][w - 1]) if w else "무승부!"
            return True
        if kind == "RESULT":
            mode, pl, rd, score, grade, angle, peak, newbest = p[1:9]
            pl, rd, score, grade = int(pl), int(rd), int(score), int(grade)
            if mode == "B" and self.battle and 1 <= pl <= 2:
                name = self.battle["names"][pl - 1]
                if 1 <= rd <= 3:
                    self.battle["rounds"][pl - 1][rd - 1] = score
                    self.battle["tot"][pl - 1] = sum(v or 0 for v in self.battle["rounds"][pl - 1])
            else:
                name = self.names["solo"] or "이름없음"
            rec = {"time": dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S"), "name": name,
                   "mode": "대전" if mode == "B" else "혼자", "player": pl, "round": rd,
                   "score": score, "grade": grade, "angle": "%.1f" % (int(angle) / 10),
                   "peak_dps": int(peak)}
            self.append(rec)
            self.last = dict(rec, newbest=newbest == "1")
            self.state = "결과: %s %d점" % (name, score)
            return True
        return False

    def turn_name(self):
        if not self.battle:
            return ""
        return self.battle["names"][self.battle["turn"][0] - 1]


# ------------------------------------------------------------------ 시리얼 / 데모 입력
def serial_reader(port, baud, q, stop):
    try:
        import serial
    except ImportError:
        sys.path.append(os.path.join(os.path.expanduser("~"), ".platformio", "penv", "Lib", "site-packages"))
        import serial
    s = None
    while not stop.is_set():
        try:
            if s is None:
                s = serial.Serial(port, baud, timeout=0.2)
                q.put(("conn", "%s 연결됨" % port))
            line = s.readline()
            if line:
                q.put(("line", line.decode("ascii", "replace")))
        except Exception as e:
            q.put(("conn", "%s 연결 끊김, 다시 시도 중 (%s)" % (port, type(e).__name__)))
            try:
                s.close()
            except Exception:
                pass
            s = None
            time.sleep(2)


def demo_reader(q, stop):
    q.put(("conn", "데모 모드 (키트 없음)"))
    seq = ["@STATE,IDLE", "@BEST,0"]
    for _ in range(2):
        seq += ["@STATE,COUNTDOWN,3", "@STATE,COUNTDOWN,2", "@STATE,COUNTDOWN,1", "@STATE,MEASURE",
                "@RESULT,S,0,0,%d,%d,500,700,0", "@STATE,IDLE"]
    seq += ["@BATTLE,START"]
    for t in range(6):
        pl, rd = t % 2 + 1, t // 2 + 1
        seq += ["@BATTLE,TURN,%d,%d" % (pl, rd), "@STATE,COUNTDOWN,3",
                "@STATE,MEASURE", "@RESULT,B,%d,%d,%%d,%%d,500,700,0" % (pl, rd)]
    seq += ["@BATTLE,END", "@STATE,IDLE"]
    tot = [0, 0]
    while not stop.is_set():
        for ln in seq:
            if stop.is_set():
                return
            if ln.startswith("@RESULT"):
                sc = random.randint(30, 999)
                ln = ln % (sc, min(5, sc // 200 + 1))
                f = ln.split(",")
                if f[1] == "B":
                    tot[int(f[2]) - 1] += sc
            if ln == "@BATTLE,START":
                tot = [0, 0]
            if ln.startswith("@BATTLE,TURN"):
                ln += ",%d,%d" % (tot[0], tot[1])
            if ln == "@BATTLE,END":
                w = 1 if tot[0] > tot[1] else 2 if tot[1] > tot[0] else 0
                ln = "@BATTLE,END,%d,%d,%d" % (tot[0], tot[1], w)
            q.put(("line", ln))
            time.sleep(0.8)


# ------------------------------------------------------------------ 화면
def run_gui(model, q, stop):
    import tkinter as tk
    from tkinter import ttk, messagebox

    root = tk.Tk()
    root.title("딱밤 측정기 랭킹")
    root.geometry("1100x680")
    BG, FG, ACC = "#1e1f24", "#f2f2f2", "#ffb020"
    root.configure(bg=BG)
    st = ttk.Style()
    st.theme_use("clam")
    st.configure("Treeview", rowheight=30, font=("맑은 고딕", 13))
    st.configure("Treeview.Heading", font=("맑은 고딕", 12, "bold"))
    st.configure("TNotebook.Tab", font=("맑은 고딕", 12), padding=(12, 6))

    def lab(parent, size, bold=False, fg=FG, **kw):
        return tk.Label(parent, bg=BG, fg=fg, font=("맑은 고딕", size, "bold" if bold else "normal"), **kw)

    left = tk.Frame(root, bg=BG)
    left.pack(side="left", fill="both", expand=True, padx=20, pady=16)
    right = tk.Frame(root, bg=BG)
    right.pack(side="right", fill="both", padx=(0, 20), pady=16)

    conn_l = lab(left, 10, fg="#9aa0a6", anchor="w")
    conn_l.pack(fill="x")
    state_l = lab(left, 20, True, anchor="w")
    state_l.pack(fill="x", pady=(4, 8))

    score_l = lab(left, 96, True, fg=ACC)
    score_l.pack()
    grade_l = lab(left, 26, True)
    grade_l.pack()
    who_l = lab(left, 14, fg="#c8c8c8")
    who_l.pack(pady=(0, 10))

    # 이름 입력
    names = tk.Frame(left, bg=BG)
    names.pack(fill="x", pady=6)
    vars_ = {}
    for i, (key, text) in enumerate((("solo", "도전자"), ("p1", "P1"), ("p2", "P2"))):
        lab(names, 13, text=text).grid(row=0, column=2 * i, sticky="e", padx=(12 if i else 0, 4))
        v = tk.StringVar()
        e = tk.Entry(names, textvariable=v, width=12, font=("맑은 고딕", 13))
        e.grid(row=0, column=2 * i + 1)
        vars_[key] = v

    # 대전 점수판
    board = tk.Frame(left, bg="#2a2c33")
    board.pack(fill="x", pady=10)
    cells = {}
    heads = ["", "1회", "2회", "3회", "합계"]
    for c, h in enumerate(heads):
        tk.Label(board, text=h, bg="#2a2c33", fg="#9aa0a6", font=("맑은 고딕", 12)).grid(row=0, column=c, padx=10, pady=4)
    for r in range(2):
        for c in range(5):
            l = tk.Label(board, text="", bg="#2a2c33", fg=FG, font=("맑은 고딕", 18, "bold"), width=7)
            l.grid(row=r + 1, column=c, padx=6, pady=4)
            cells[(r, c)] = l
    battle_l = lab(left, 22, True, fg=ACC)
    battle_l.pack()

    # 랭킹
    nb = ttk.Notebook(right)
    nb.pack(fill="both", expand=True)
    t1 = ttk.Treeview(nb, columns=("rk", "name", "score", "grade", "tries"), show="headings", height=12)
    for c, h, w in (("rk", "순위", 50), ("name", "이름", 150), ("score", "최고 점수", 100),
                    ("grade", "등급", 140), ("tries", "도전", 60)):
        t1.heading(c, text=h)
        t1.column(c, width=w, anchor="center")
    nb.add(t1, text="최고 점수 TOP 10")
    t2 = ttk.Treeview(nb, columns=("rk", "name", "score", "diff"), show="headings", height=12)
    for c, h, w in (("rk", "순위", 50), ("name", "이름", 150), ("score", "점수", 100), ("diff", "100과 차이", 120)):
        t2.heading(c, text=h)
        t2.column(c, width=w, anchor="center")
    nb.add(t2, text="100점 맞추기")
    best_l = tk.Label(right, bg=BG, fg="#9aa0a6", font=("맑은 고딕", 11), anchor="w")
    best_l.pack(fill="x", pady=(6, 0))

    def do_reset():
        if messagebox.askyesno("랭킹 초기화", "PC 랭킹 기록을 모두 지울까요?\n(파일은 .bak.csv 로 백업됩니다)"):
            model.reset()
            redraw()
    tk.Button(right, text="랭킹 초기화", command=do_reset, font=("맑은 고딕", 11)).pack(anchor="e", pady=6)

    def redraw():
        state_l.configure(text=model.state)
        if model.last:
            r = model.last
            score_l.configure(text=str(r["score"]))
            grade_l.configure(text="Lv %d  %s%s" % (r["grade"], GRADE_MSG.get(r["grade"], ""),
                                                   "   ★ 키트 신기록!" if r.get("newbest") else ""))
            who_l.configure(text="%s · %s · 각도 %s° · 최대 %s°/s" % (r["name"], r["mode"], r["angle"], r["peak_dps"]))
        else:
            score_l.configure(text="---")
        b = model.battle
        for rr in range(2):
            cells[(rr, 0)].configure(text=b["names"][rr] if b else ("P1", "P2")[rr])
            for c in range(3):
                v = b["rounds"][rr][c] if b else None
                cells[(rr, c + 1)].configure(text="" if v is None else str(v))
            cells[(rr, 4)].configure(text=str(b["tot"][rr]) if b else "", fg=ACC)
            hl = b and not b["winner_set"] and b["turn"][0] == rr + 1
            cells[(rr, 0)].configure(fg=ACC if hl else FG)
        if b and b["winner_set"]:
            battle_l.configure(text=("🏆 %s 승리!" % b["names"][b["winner"] - 1]) if b["winner"] else "무승부!")
        else:
            battle_l.configure(text="")
        t1.delete(*t1.get_children())
        for i, (name, sc, gr, tries, _) in enumerate(model.top_scores(), 1):
            t1.insert("", "end", values=(i, name, sc, "%d %s" % (gr, GRADE_MSG.get(gr, "")), tries))
        t2.delete(*t2.get_children())
        for i, (name, sc, d, _) in enumerate(model.closest(), 1):
            t2.insert("", "end", values=(i, name, sc, d))
        best_l.configure(text="키트 최고 기록: %s   ·   전체 기록 %d개" %
                         ("-" if model.kit_best is None else model.kit_best, len(model.records)))

    def poll():
        for k, v in vars_.items():
            model.names[k] = v.get().strip()
        changed = False
        try:
            while True:
                kind, val = q.get_nowait()
                if kind == "conn":
                    conn_l.configure(text=val)
                elif model.handle(val):
                    changed = True
        except queue.Empty:
            pass
        if changed:
            redraw()
        root.after(50, poll)

    def on_close():
        stop.set()
        root.destroy()
    root.protocol("WM_DELETE_WINDOW", on_close)
    redraw()
    poll()
    root.mainloop()


# ------------------------------------------------------------------ 점검
def selftest():
    import tempfile
    path = os.path.join(tempfile.mkdtemp(), "r.csv")
    m = Model(path)
    m.names.update(solo="김", p1="이", p2="박")
    lines = ["@STATE,IDLE", "@BEST,0", "@STATE,COUNTDOWN,3", "@STATE,MEASURE",
             "@RESULT,S,0,0,455,3,455,559,1", "@BEST,455",
             "@RESULT,S,0,0,98,1,98,128,0",
             "@BATTLE,START", "@BATTLE,TURN,1,1,0,0", "@RESULT,B,1,1,300,2,300,500,0",
             "@BATTLE,TURN,2,1,300,0", "@RESULT,B,2,1,120,1,120,300,0",
             "@BATTLE,TURN,1,2,300,120", "@RESULT,B,1,2,500,3,500,600,1",
             "@BATTLE,TURN,2,2,800,120", "@RESULT,B,2,2,700,4,700,800,0",
             "@BATTLE,TURN,1,3,800,820", "@RESULT,B,1,3,100,1,100,200,0",
             "@BATTLE,TURN,2,3,900,820", "@RESULT,B,2,3,90,1,90,150,0",
             "@BATTLE,END,900,910,2", "junk line", "[123] IDLE  best=500"]
    for ln in lines:
        m.handle(ln)
    top = m.top_scores()
    near = m.closest()
    m2 = Model(path)                     # 다시 읽기
    ok = (top[0][:2] == ("박", 700) and top[1][:2] == ("이", 500) and top[2][:2] == ("김", 455)
          and near[0][:3] == ("이", 100, 0) and m.battle["winner"] == 2
          and m.battle["rounds"] == [[300, 500, 100], [120, 700, 90]] and m.battle["tot"] == [900, 910]
          and len(m2.records) == 8 and m.kit_best == 455)
    print("top:", top[:3])
    print("closest:", near[:3])
    print("battle:", m.battle["rounds"], m.battle["tot"], "winner", m.battle["winner"])
    print("reloaded records:", len(m2.records), "->", "PASS" if ok else "FAIL")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="COM5")
    ap.add_argument("--baud", type=int, default=38400)
    ap.add_argument("--demo", action="store_true")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        selftest()
    q = queue.Queue()
    stop = threading.Event()
    model = Model(os.path.join(ROOT, "ranking_demo.csv") if a.demo else CSV_PATH)
    th = threading.Thread(target=(lambda: demo_reader(q, stop)) if a.demo else
                          (lambda: serial_reader(a.port, a.baud, q, stop)), daemon=True)
    th.start()
    run_gui(model, q, stop)
