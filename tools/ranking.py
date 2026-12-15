"""
딱밤 측정기 PC 랭킹·게임 화면

키트: SW3 = RUN, 그냥 리셋 (측정 모드). 결과가 나올 때마다 '@RESULT,...' 한 줄을 보낸다.
PC  : python tools/ranking.py              (COM5, 38400bps)
      python tools/ranking.py --demo       (키트 없이 가짜 결과로 화면 확인)
      python tools/ranking.py --selftest   (화면 없이 게임 규칙·랭킹 계산 점검)

게임 모드 (화면 위쪽에서 고름, 키트는 그냥 SW1로 치면 됨)
  자유 도전    : 세게 칠수록 좋음
  목표 맞추기  : 목표 점수(1~999, 직접 입력 또는 '랜덤')에 가까울수록 좋음
                 '맞힐 때마다 새 목표'를 켜면 매번 목표가 바뀜
  똑같이 N번   : N번(2~5) 연속으로 쳐서 최고-최저 차이가 작을수록 좋음
  점점 세게    : 앞 점수보다 높게 계속 치기. 몇 단까지 올라갔는지 겨룸
  2인 대전     : 키트 대기 화면에서 SW2 (P1·P2 이름 칸 사용)

그 밖에: 칭호(업적), 개인 최고 갱신 알림, 등급별 랜덤 멘트, 최근 점수 그래프,
PC 효과음(키트 부저는 꺼져 있음), '오늘만' 랭킹 보기. 설정은 다시 켜도 유지.

저장 (data/, git에는 안 올림)
  ranking.csv           타격 하나하나
  ranking_games.csv     게임 한 판의 결과 (목표·똑같이·점점 세게)
  ranking_badges.csv    받은 칭호
  ranking_settings.json 화면 설정

tkinter는 Windows용 Python에 기본으로 들어 있다. pyserial이 없으면 PlatformIO에
딸린 것을 빌려 쓴다 (없으면: pip install pyserial).
"""
import argparse
import csv
import datetime as dt
import json
import os
import queue
import random
import sys
import threading
import time

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data")

REC_FIELDS = ["time", "name", "mode", "player", "round", "score", "grade", "angle", "peak_dps", "game", "target"]
GAME_FIELDS = ["time", "name", "game", "n", "value", "detail"]
BADGE_FIELDS = ["time", "name", "badge"]

GRADE_MSG = {1: "모기 물림", 2: "살짝 톡", 3: "제대로 딱!", 4: "아야! 아프다", 5: "이마에 혹 남"}
COMMENTS = {
    1: ["모기도 이것보단 세게 물어요", "혹시 손가락 쉬는 중?", "바람이 스쳐 간 줄", "간지럽다…"],
    2: ["톡! 귀여운 딱밤", "몸풀기 끝났죠?", "아직 반도 안 왔어요", "예의 바른 딱밤"],
    3: ["오, 제법인데?", "이건 좀 아프겠다", "딱 소리 났다!", "평균 이상의 손가락"],
    4: ["아야! 진짜 아프다", "손가락 근육 무엇?", "이마가 빨개졌어요", "벌칙으로 쓰면 안 될 세기"],
    5: ["이마에 혹 났습니다", "전설의 딱밤", "판이 날아갈 뻔", "손가락 국가대표"],
}
MODES = [("free", "자유 도전"), ("target", "목표 맞추기"), ("same", "똑같이 N번"), ("ladder", "점점 세게")]
MODE_NAME = dict(MODES)

BADGES = {
    "first":    ("첫 딱밤", "처음으로 기록을 남김"),
    "perfect":  ("만점왕", "999점"),
    "mosquito": ("모기 장인", "1~30점, 일부러 약하게 치기도 기술"),
    "bullseye": ("명사수", "목표 점수를 정확히 맞춤"),
    "close":    ("근접 사격", "목표와 5점 이내"),
    "robot":    ("기계 손가락", "똑같이 N번에서 차이 20점 이내"),
    "stairs":   ("계단 오르기", "점점 세게 5단 이상"),
    "regular":  ("단골손님", "10번 이상 도전"),
    "comeback": ("역전승", "2인 대전에서 마지막 회차에 뒤집음"),
    "pb5":      ("성장 중", "개인 최고 기록을 5번 갱신"),
}

DEFAULT_SETTINGS = {"mode": "free", "target": 100, "auto_random": False, "same_n": 3,
                    "sound": True, "today_only": False}


def now_str():
    return dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S")


def today_str():
    return dt.datetime.now().strftime("%Y-%m-%d")


class Store:
    """CSV 하나 (헤더가 바뀌어도 예전 파일을 읽을 수 있게)"""

    def __init__(self, path, fields):
        self.path, self.fields = path, fields
        self.rows = []
        if os.path.exists(path):
            with open(path, encoding="utf-8-sig") as f:
                for r in csv.DictReader(f):
                    self.rows.append({k: r.get(k, "") or "" for k in fields})

    def add(self, row):
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        new = not os.path.exists(self.path)
        with open(self.path, "a", newline="", encoding="utf-8-sig") as f:
            w = csv.DictWriter(f, fieldnames=self.fields)
            if new:
                w.writeheader()
            w.writerow({k: row.get(k, "") for k in self.fields})
        self.rows.append({k: str(row.get(k, "")) for k in self.fields})

    def backup_and_clear(self, stamp):
        if os.path.exists(self.path):
            os.replace(self.path, self.path.replace(".csv", "_%s.bak.csv" % stamp))
        self.rows = []


# ------------------------------------------------------------------ 게임 규칙·기록 (화면과 무관)
class Model:
    def __init__(self, root=ROOT, prefix="ranking"):
        p = lambda s: os.path.join(root, prefix + s)
        self.recs = Store(p(".csv"), REC_FIELDS)
        self.games = Store(p("_games.csv"), GAME_FIELDS)
        self.badges = Store(p("_badges.csv"), BADGE_FIELDS)
        self.settings_path = p("_settings.json")
        self.settings = dict(DEFAULT_SETTINGS)
        if os.path.exists(self.settings_path):
            try:
                with open(self.settings_path, encoding="utf-8") as f:
                    self.settings.update(json.load(f))
            except (OSError, ValueError):
                pass
        self.state = "연결 대기"
        self.kit_best = None
        self.last = None
        self.names = {"solo": "", "p1": "", "p2": ""}
        self.battle = None
        self.run = []                 # 진행 중인 게임(똑같이·점점 세게)의 점수들
        self.run_name = None
        self.game_msg = ""

    def save_settings(self):
        os.makedirs(os.path.dirname(self.settings_path), exist_ok=True)
        with open(self.settings_path, "w", encoding="utf-8") as f:
            json.dump(self.settings, f, ensure_ascii=False, indent=1)

    def set_setting(self, k, v):
        if self.settings.get(k) == v:
            return
        self.settings[k] = v
        if k in ("mode", "same_n"):
            self.reset_run()
        self.save_settings()

    def reset_all(self):
        stamp = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
        for s in (self.recs, self.games, self.badges):
            s.backup_and_clear(stamp)
        self.reset_run()

    def reset_run(self):
        self.run, self.run_name = [], None
        self.game_msg = self.mode_intro()

    def new_target(self):
        self.settings["target"] = random.randint(1, 999)
        self.save_settings()
        self.game_msg = self.mode_intro()
        return self.settings["target"]

    def mode_intro(self):
        m = self.settings["mode"]
        if m == "target":
            return "목표 %d점에 맞춰 보세요" % self.settings["target"]
        if m == "same":
            return "%d번 연속으로 똑같은 세기로!" % self.settings["same_n"]
        if m == "ladder":
            return "앞 점수보다 높게, 몇 단까지 갈 수 있을까?"
        return "세게 칠수록 높은 점수"

    # ---- 조회
    def _today(self, rows):
        if not self.settings.get("today_only"):
            return rows
        t = today_str()
        return [r for r in rows if r["time"].startswith(t)]

    def scores_of(self, name):
        return [int(r["score"]) for r in self.recs.rows if r["name"] == name]

    def top_scores(self, n=10):
        best, tries = {}, {}
        for r in self._today(self.recs.rows):
            k, s = r["name"], int(r["score"])
            tries[k] = tries.get(k, 0) + 1
            if k not in best or s > best[k][0]:
                best[k] = (s, int(r["grade"]), r["time"])
        out = sorted(best.items(), key=lambda kv: (-kv[1][0], kv[1][2]))[:n]
        return [(k, v[0], v[1], tries[k]) for k, v in out]

    def game_board(self, game, n=10, lower_better=True, same_n=None):
        best = {}
        for r in self._today(self.games.rows):
            if r["game"] != game or (same_n and r["n"] != str(same_n)):
                continue
            k, v = r["name"], int(r["value"])
            if k not in best or (v < best[k][0] if lower_better else v > best[k][0]):
                best[k] = (v, r["detail"], r["time"])
        out = sorted(best.items(), key=lambda kv: ((kv[1][0] if lower_better else -kv[1][0]), kv[1][2]))[:n]
        return [(k, v[0], v[1]) for k, v in out]

    def badges_of(self):
        out = {}
        for r in self.badges.rows:
            out.setdefault(r["name"], []).append(BADGES.get(r["badge"], (r["badge"],))[0])
        return sorted(out.items(), key=lambda kv: -len(kv[1]))

    def recent(self, n=15):
        return list(reversed(self.recs.rows[-n:]))

    def today_king(self):
        t = today_str()
        rows = [r for r in self.recs.rows if r["time"].startswith(t)]
        if not rows:
            return None
        r = max(rows, key=lambda r: int(r["score"]))
        return r["name"], int(r["score"])

    # ---- 칭호
    def _has(self, name, b):
        return any(r["name"] == name and r["badge"] == b for r in self.badges.rows)

    def _give(self, name, b, ev):
        if name and not self._has(name, b):
            self.badges.add({"time": now_str(), "name": name, "badge": b})
            ev.append(("badge", "%s — %s 칭호 획득!" % (name, BADGES[b][0])))

    # ---- 키트가 보낸 한 줄 처리 → 화면에 알릴 사건 목록
    def handle(self, line):
        line = line.strip()
        if not line.startswith("@"):
            return []
        p = line[1:].split(",")
        kind, ev = p[0], [("redraw", None)]
        try:
            if kind == "STATE":
                if p[1] == "IDLE":
                    self.state = "대기 중 — 키트에서 SW1(혼자) / SW2(2인 대전)"
                elif p[1] == "COUNTDOWN":
                    who = self.turn_name() + " " if self.battle and not self.battle["done"] else ""
                    self.state = "%s준비… %s" % (who, p[2] if len(p) > 2 else "")
                    ev.append(("sound", "count"))
                elif p[1] == "MEASURE":
                    self.state = "지금 때리세요!"
                    ev.append(("sound", "go"))
            elif kind == "BEST":
                self.kit_best = int(p[1])
            elif kind == "BATTLE":
                self._battle(p, ev)
            elif kind == "RESULT":
                self._result(p, ev)
            else:
                return []
        except (IndexError, ValueError):
            return []
        return ev

    def _battle(self, p, ev):
        if p[1] == "START":
            self.battle = {"names": [self.names["p1"] or "P1", self.names["p2"] or "P2"],
                           "rounds": [[None] * 3, [None] * 3], "tot": [0, 0],
                           "turn": (1, 1), "winner": 0, "done": False, "lead_before_last": None}
            self.state = "2인 대전 시작!"
        elif p[1] == "TURN" and self.battle:
            pl, rd = int(p[2]), int(p[3])
            self.battle["turn"] = (pl, rd)
            self.battle["tot"] = [int(p[4]), int(p[5])]
            if pl == 1 and rd == 3:
                t = self.battle["tot"]
                self.battle["lead_before_last"] = 1 if t[0] > t[1] else 2 if t[1] > t[0] else 0
            self.state = "%s 차례 (%d/3) — 키트에서 SW1" % (self.battle["names"][pl - 1], rd)
        elif p[1] == "END" and self.battle:
            b = self.battle
            b["tot"] = [int(p[2]), int(p[3])]
            b["winner"], b["done"] = int(p[4]), True
            if b["winner"]:
                wn = b["names"][b["winner"] - 1]
                self.state = "%s 승리! (%d : %d)" % (wn, b["tot"][0], b["tot"][1])
                if b["lead_before_last"] and b["lead_before_last"] != b["winner"]:
                    self._give(wn, "comeback", ev)
                self.games.add({"time": now_str(), "name": wn, "game": "battle_win", "n": 1,
                                "value": abs(b["tot"][0] - b["tot"][1]),
                                "detail": "%s %d : %d %s" % (b["names"][0], b["tot"][0], b["tot"][1], b["names"][1])})
            else:
                self.state = "무승부! (%d : %d)" % tuple(b["tot"])
            ev.append(("sound", "fanfare"))

    def _result(self, p, ev):
        mode, pl, rd, score, grade, angle, peak, newbest = p[1:9]
        pl, rd, score, grade = int(pl), int(rd), int(score), int(grade)
        battle = mode == "B" and self.battle and 1 <= pl <= 2
        if battle:
            name = self.battle["names"][pl - 1]
            if 1 <= rd <= 3:
                self.battle["rounds"][pl - 1][rd - 1] = score
                self.battle["tot"][pl - 1] = sum(v or 0 for v in self.battle["rounds"][pl - 1])
            game = "battle"
        else:
            name = self.names["solo"] or "이름없음"
            game = self.settings["mode"]
        target = self.settings["target"] if game == "target" else ""
        prev = self.scores_of(name)
        pb = bool(prev) and score > max(prev)
        rec = {"time": now_str(), "name": name, "mode": "대전" if battle else "혼자", "player": pl,
               "round": rd, "score": score, "grade": grade, "angle": "%.1f" % (int(angle) / 10),
               "peak_dps": int(peak), "game": game, "target": target}
        self.recs.add(rec)
        self.last = dict(rec, newbest=newbest == "1", pb=pb, comment=random.choice(COMMENTS.get(grade, [""])))
        self.state = "%s  %d점" % (name, score)
        ev.append(("sound", "grade%d" % grade))
        ev.append(("count", score))

        if not prev:
            self._give(name, "first", ev)
        if pb:
            ev.append(("toast", "%s 개인 최고 기록 갱신! %d → %d" % (name, max(prev), score)))
            n_pb, m = 0, -1
            for s in prev + [score]:
                if s > m:
                    if m >= 0:
                        n_pb += 1
                    m = s
            if n_pb >= 5:
                self._give(name, "pb5", ev)
        if score >= 999:
            self._give(name, "perfect", ev)
        if 1 <= score <= 30:
            self._give(name, "mosquito", ev)
        if len(prev) + 1 >= 10:
            self._give(name, "regular", ev)
        if not battle:
            self._game_step(name, score, ev)

    def _game_step(self, name, score, ev):
        m = self.settings["mode"]
        if m == "target":
            t = self.settings["target"]
            d = abs(score - t)
            self.games.add({"time": now_str(), "name": name, "game": "target", "n": 1, "value": d,
                            "detail": "%d / 목표 %d" % (score, t)})
            if d == 0:
                self.game_msg = "정확히 %d점! 소름…" % t
                self._give(name, "bullseye", ev)
            elif d <= 5:
                self.game_msg = "목표 %d, %d점 차이! 거의 다 왔어요" % (t, d)
                self._give(name, "close", ev)
            else:
                self.game_msg = "목표 %d까지 %d점 %s" % (t, d, "모자라요" if score < t else "넘쳤어요")
            if self.settings.get("auto_random"):
                self.game_msg += "  →  새 목표 %d" % self.new_target()
            return
        if m in ("same", "ladder"):
            if self.run_name != name:
                self.run, self.run_name = [], name
        if m == "same":
            n = int(self.settings["same_n"])
            self.run.append(score)
            if len(self.run) < n:
                self.game_msg = "%d/%d: %s" % (len(self.run), n, ", ".join(map(str, self.run)))
                return
            spread = max(self.run) - min(self.run)
            self.games.add({"time": now_str(), "name": name, "game": "same", "n": n, "value": spread,
                            "detail": ", ".join(map(str, self.run))})
            self.game_msg = "%s → 차이 %d점%s" % (", ".join(map(str, self.run)), spread,
                                                "  (기계인가요?)" if spread <= 20 else "")
            if spread <= 20:
                self._give(name, "robot", ev)
            ev.append(("sound", "fanfare"))
            self.run = []
        elif m == "ladder":
            if self.run and score <= self.run[-1]:
                steps = len(self.run)
                self.games.add({"time": now_str(), "name": name, "game": "ladder", "n": 1, "value": steps,
                                "detail": " < ".join(map(str, self.run)) + "  (✗ %d)" % score})
                self.game_msg = "%d점은 %d점보다 낮아요! %d단에서 끝" % (score, self.run[-1], steps)
                if steps >= 5:
                    self._give(name, "stairs", ev)
                ev.append(("sound", "fail"))
                self.run = []
            else:
                self.run.append(score)
                self.game_msg = "%d단! %s  — 다음은 %d점보다 높게" % (len(self.run), " < ".join(map(str, self.run)), score)
        else:
            self.game_msg = random.choice(COMMENTS.get(min(5, score // 200 + 1), [""]))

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
    q.put(("conn", "데모 모드 (키트 없음) — 위에서 게임 모드를 바꿔 보세요"))

    def say(ln, wait=0.5):
        q.put(("line", ln))
        time.sleep(wait)

    def hit(mode="S", pl=0, rd=0):
        sc = random.randint(20, 999)
        for c in (3, 2, 1):
            say("@STATE,COUNTDOWN,%d" % c, 0.4)
        say("@STATE,MEASURE", 0.6)
        say("@RESULT,%s,%d,%d,%d,%d,%d,700,0" % (mode, pl, rd, sc, min(5, sc // 200 + 1), sc), 2.5)
        return sc

    say("@STATE,IDLE")
    while not stop.is_set():
        for _ in range(4):
            hit()
            if stop.is_set():
                return
        say("@BATTLE,START")
        tot = [0, 0]
        for t in range(6):
            pl, rd = t % 2 + 1, t // 2 + 1
            say("@BATTLE,TURN,%d,%d,%d,%d" % (pl, rd, tot[0], tot[1]))
            tot[pl - 1] += hit("B", pl, rd)
            if stop.is_set():
                return
        say("@BATTLE,END,%d,%d,%d" % (tot[0], tot[1], 1 if tot[0] > tot[1] else 2 if tot[1] > tot[0] else 0), 3)
        say("@STATE,IDLE")


# ------------------------------------------------------------------ 효과음 (Windows)
SOUNDS = {
    "count": [(880, 90)], "go": [(1320, 250)], "fail": [(400, 200), (300, 350)],
    "grade1": [(400, 150)], "grade2": [(500, 120), (600, 150)],
    "grade3": [(600, 100), (750, 100), (900, 180)],
    "grade4": [(700, 90), (900, 90), (1100, 90), (1300, 200)],
    "grade5": [(800, 80), (1000, 80), (1200, 80), (1600, 120), (2000, 300)],
    "fanfare": [(784, 120), (988, 120), (1175, 120), (1568, 350)],
    "badge": [(1568, 90), (2093, 200)],
}


def play(name):
    try:
        import winsound
    except ImportError:
        return

    def run():
        for f, d in SOUNDS.get(name, []):
            winsound.Beep(f, d)
    threading.Thread(target=run, daemon=True).start()


# ------------------------------------------------------------------ 화면
def run_gui(model, q, stop):
    import tkinter as tk
    from tkinter import ttk, messagebox

    BG, PANEL, FG, SUB, ACC, GOOD = "#1e1f24", "#2a2c33", "#f2f2f2", "#9aa0a6", "#ffb020", "#5cd68b"
    F = "맑은 고딕"
    root = tk.Tk()
    root.title("딱밤 측정기")
    # 화면 크기에 맞춰 글자 크기를 줄이거나 키움 (기준: 높이 1000)
    K = max(0.6, min(1.4, root.winfo_screenheight() / 1000))
    z = lambda n: max(8, int(round(n * K)))
    root.geometry("%dx%d" % (min(1280, root.winfo_screenwidth() - 40), min(800, root.winfo_screenheight() - 80)))
    try:
        root.state("zoomed")
    except tk.TclError:
        pass
    root.configure(bg=BG)
    st = ttk.Style()
    st.theme_use("clam")
    st.configure("Treeview", rowheight=int(28 * K), font=(F, z(12)), background=PANEL, fieldbackground=PANEL, foreground=FG)
    st.configure("Treeview.Heading", font=(F, z(11), "bold"))
    st.configure("TNotebook", background=BG)
    st.configure("TNotebook.Tab", font=(F, z(11)), padding=(10, 5))

    def lab(parent, size, bold=False, fg=FG, bg=BG, **kw):
        return tk.Label(parent, bg=bg, fg=fg, font=(F, z(size), "bold" if bold else "normal"), **kw)

    # ---- 위: 게임 설정 줄
    bar = tk.Frame(root, bg=PANEL)
    bar.pack(fill="x")
    mode_v = tk.StringVar(value=model.settings["mode"])
    lab(bar, 12, True, bg=PANEL, text="  게임").pack(side="left", padx=(6, 4), pady=8)
    for key, text in MODES:
        tk.Radiobutton(bar, text=text, value=key, variable=mode_v, bg=PANEL, fg=FG, selectcolor=BG,
                       activebackground=PANEL, font=(F, z(12)), command=lambda: on_mode()).pack(side="left", padx=2)
    sep = lambda: tk.Frame(bar, bg=SUB, width=1, height=24).pack(side="left", padx=10)
    sep()
    lab(bar, 11, bg=PANEL, text="목표").pack(side="left")
    target_v = tk.IntVar(value=model.settings["target"])
    tk.Spinbox(bar, from_=1, to=999, width=5, textvariable=target_v, font=(F, z(12)),
               command=lambda: on_target()).pack(side="left", padx=4)
    tk.Button(bar, text="랜덤", font=(F, z(10)), command=lambda: (target_v.set(model.new_target()), redraw())).pack(side="left")
    auto_v = tk.BooleanVar(value=model.settings["auto_random"])
    tk.Checkbutton(bar, text="칠 때마다 새 목표", variable=auto_v, bg=PANEL, fg=FG, selectcolor=BG,
                   activebackground=PANEL, font=(F, z(10)), command=lambda: model.set_setting("auto_random", auto_v.get())).pack(side="left", padx=4)
    sep()
    lab(bar, 11, bg=PANEL, text="N =").pack(side="left")
    n_v = tk.IntVar(value=model.settings["same_n"])
    tk.Spinbox(bar, from_=2, to=5, width=3, textvariable=n_v, font=(F, z(12)),
               command=lambda: on_n()).pack(side="left", padx=4)
    sep()
    sound_v = tk.BooleanVar(value=model.settings["sound"])
    tk.Checkbutton(bar, text="효과음", variable=sound_v, bg=PANEL, fg=FG, selectcolor=BG, activebackground=PANEL,
                   font=(F, z(10)), command=lambda: model.set_setting("sound", sound_v.get())).pack(side="left")
    today_v = tk.BooleanVar(value=model.settings["today_only"])
    tk.Checkbutton(bar, text="오늘 기록만", variable=today_v, bg=PANEL, fg=FG, selectcolor=BG, activebackground=PANEL,
                   font=(F, z(10)), command=lambda: (model.set_setting("today_only", today_v.get()), redraw())).pack(side="left")

    toast_l = lab(root, 15, True, fg=BG, bg=BG)
    toast_l.pack(fill="x")

    left = tk.Frame(root, bg=BG)
    left.pack(side="left", fill="both", expand=True, padx=20, pady=6)
    right = tk.Frame(root, bg=BG)
    right.pack(side="right", fill="both", padx=(0, 16), pady=6)

    top = tk.Frame(left, bg=BG)
    top.pack(fill="x")
    conn_l = lab(top, 10, fg=SUB, anchor="w")
    conn_l.pack(side="left")
    king_l = lab(top, 11, fg=ACC, anchor="e")
    king_l.pack(side="right")
    state_l = lab(left, 18, True, anchor="w")
    state_l.pack(fill="x", pady=(2, 0))

    score_l = lab(left, 72, True, fg=ACC)
    score_l.pack()
    grade_l = lab(left, 22, True)
    grade_l.pack()
    comment_l = lab(left, 14, fg="#c8c8c8")
    comment_l.pack()
    game_l = lab(left, 15, True, fg=GOOD, wraplength=640)
    game_l.pack(pady=(8, 4))

    graph = tk.Canvas(left, height=int(110 * K), bg=PANEL, highlightthickness=0)
    graph.pack(fill="x", pady=4)

    names = tk.Frame(left, bg=BG)
    names.pack(fill="x", pady=6)
    vars_ = {}
    for i, (key, text) in enumerate((("solo", "도전자"), ("p1", "P1"), ("p2", "P2"))):
        lab(names, 12, text=text).grid(row=0, column=2 * i, sticky="e", padx=(14 if i else 0, 4))
        v = tk.StringVar()
        tk.Entry(names, textvariable=v, width=12, font=(F, z(13))).grid(row=0, column=2 * i + 1)
        vars_[key] = v

    board = tk.Frame(left, bg=PANEL)
    board.pack(fill="x", pady=6)
    cells = {}
    for c, h in enumerate(["", "1회", "2회", "3회", "합계"]):
        lab(board, 11, fg=SUB, bg=PANEL, text=h).grid(row=0, column=c, padx=10, pady=2)
    for r in range(2):
        for c in range(5):
            l = lab(board, 16, True, bg=PANEL, width=8)
            l.grid(row=r + 1, column=c, padx=4, pady=2)
            cells[(r, c)] = l
    battle_l = lab(left, 18, True, fg=ACC)
    battle_l.pack()

    # ---- 오른쪽: 랭킹 탭
    nb = ttk.Notebook(right)
    nb.pack(fill="both", expand=True)

    def table(title, cols):
        t = ttk.Treeview(nb, columns=[c for c, _, _ in cols], show="headings", height=16)
        for c, h, w in cols:
            t.heading(c, text=h)
            t.column(c, width=int(w * K), anchor="center")
        nb.add(t, text=title)
        return t
    t_top = table("최고 점수", [("rk", "순위", 44), ("name", "이름", 120), ("v", "점수", 70), ("g", "등급", 120), ("n", "도전", 50)])
    t_tgt = table("목표 맞추기", [("rk", "순위", 44), ("name", "이름", 120), ("v", "차이", 60), ("d", "점수 / 목표", 160)])
    t_same = table("똑같이 N번", [("rk", "순위", 44), ("name", "이름", 120), ("v", "차이", 60), ("d", "점수들", 160)])
    t_lad = table("점점 세게", [("rk", "순위", 44), ("name", "이름", 120), ("v", "단", 50), ("d", "기록", 200)])
    t_win = table("대전 승리", [("rk", "순위", 44), ("name", "이름", 120), ("v", "승", 50), ("d", "최근 경기", 220)])
    t_bdg = table("칭호", [("name", "이름", 120), ("n", "개수", 50), ("d", "칭호", 260)])
    t_rec = table("최근 기록", [("t", "시각", 80), ("name", "이름", 110), ("v", "점수", 60), ("m", "게임", 100)])
    info_l = lab(right, 10, fg=SUB, anchor="w")
    info_l.pack(fill="x", pady=(6, 0))

    def do_reset():
        if messagebox.askyesno("기록 초기화", "PC의 랭킹·게임·칭호 기록을 모두 지울까요?\n(파일은 .bak.csv 로 백업됩니다)"):
            model.reset_all()
            redraw()
    tk.Button(right, text="기록 초기화", command=do_reset, font=(F, z(10))).pack(anchor="e", pady=4)

    # ---- 동작
    def on_mode():
        model.set_setting("mode", mode_v.get())
        tabs = {"free": 0, "target": 1, "same": 2, "ladder": 3}
        nb.select(tabs.get(mode_v.get(), 0))
        redraw()

    def on_target():
        try:
            model.set_setting("target", max(1, min(999, int(target_v.get()))))
            model.game_msg = model.mode_intro()
            redraw()
        except (tk.TclError, ValueError):
            pass

    def on_n():
        try:
            model.set_setting("same_n", max(2, min(5, int(n_v.get()))))
            redraw()
        except (tk.TclError, ValueError):
            pass

    toast_q = []

    def toast(msg, color=ACC):
        toast_q.append((msg, color))
        if len(toast_q) == 1:
            show_toast()

    def show_toast():
        if not toast_q:
            toast_l.configure(text="", bg=BG)
            return
        msg, color = toast_q[0]
        toast_l.configure(text=msg, bg=color, fg=BG)

        def nxt():
            toast_q.pop(0)
            show_toast()
        root.after(2800, nxt)

    anim = {"id": None}

    def count_up(target, t0=None):
        if anim["id"]:
            root.after_cancel(anim["id"])
        t0 = t0 or time.time()
        k = min(1.0, (time.time() - t0) / 0.8)
        score_l.configure(text=str(int(target * (1 - (1 - k) ** 3))))
        if k < 1:
            anim["id"] = root.after(30, lambda: count_up(target, t0))

    def draw_graph():
        graph.delete("all")
        w = graph.winfo_width() or 600
        h = int(graph.cget("height"))
        name = (model.last or {}).get("name") or model.names["solo"] or "이름없음"
        sc = model.scores_of(name)[-25:]
        graph.create_text(w - 10, 6, text="%s 최근 %d번" % (name, len(sc)), anchor="ne", fill=SUB, font=(F, z(10)))
        if model.settings["mode"] == "target":
            y = h - 10 - model.settings["target"] / 999 * (h - 30)
            graph.create_line(0, y, w, y, fill=GOOD, dash=(4, 3))
            graph.create_text(w - 6, y - 8, text="목표 %d" % model.settings["target"], anchor="e", fill=GOOD, font=(F, z(9)))
        if len(sc) < 1:
            return
        step = (w - 40) / max(len(sc) - 1, 1)
        pts = [(20 + i * step, h - 10 - s / 999 * (h - 30)) for i, s in enumerate(sc)]
        if len(pts) > 1:
            graph.create_line(*[c for p in pts for c in p], fill=ACC, width=2)
        for i, (x, y) in enumerate(pts):
            r = 5 if i == len(pts) - 1 else 3
            graph.create_oval(x - r, y - r, x + r, y + r, fill=ACC if i == len(pts) - 1 else FG, outline="")
        mx = max(sc)
        i = sc.index(mx)
        graph.create_text(pts[i][0], pts[i][1] - 10, text=str(mx), fill=ACC, font=(F, z(9), "bold"))

    def fill(t, rows):
        t.delete(*t.get_children())
        for r in rows:
            t.insert("", "end", values=r)

    def redraw():
        state_l.configure(text=model.state)
        r = model.last
        if r:
            grade_l.configure(text="Lv %s  %s" % (r["grade"], GRADE_MSG.get(int(r["grade"]), "")))
            extra = []
            if r.get("pb"):
                extra.append("개인 최고!")
            if r.get("newbest"):
                extra.append("키트 신기록!")
            comment_l.configure(text="%s · %s   %s%s" % (r["name"], r["comment"], " ★ ".join(extra),
                                                       "  (각도 %s°)" % r["angle"]))
        elif score_l.cget("text") == "":
            score_l.configure(text="---")
        game_l.configure(text="[%s] %s" % (MODE_NAME[model.settings["mode"]], model.game_msg or model.mode_intro()))
        b = model.battle
        for rr in range(2):
            cells[(rr, 0)].configure(text=b["names"][rr] if b else ("P1", "P2")[rr],
                                     fg=ACC if b and not b["done"] and b["turn"][0] == rr + 1 else FG)
            for c in range(3):
                v = b["rounds"][rr][c] if b else None
                cells[(rr, c + 1)].configure(text="" if v is None else str(v))
            cells[(rr, 4)].configure(text=str(b["tot"][rr]) if b else "", fg=ACC)
        battle_l.configure(text=("🏆 %s 승리!" % b["names"][b["winner"] - 1] if b["winner"] else "무승부!")
                           if b and b["done"] else "")
        king = model.today_king()
        king_l.configure(text="오늘의 딱밤왕: %s (%d점)" % king if king else "")

        fill(t_top, [(i, n, s, "%d %s" % (g, GRADE_MSG.get(g, "")), c) for i, (n, s, g, c) in enumerate(model.top_scores(), 1)])
        fill(t_tgt, [(i, n, v, d) for i, (n, v, d) in enumerate(model.game_board("target"), 1)])
        sn = model.settings["same_n"]
        nb.tab(t_same, text="똑같이 %d번" % sn)
        fill(t_same, [(i, n, v, d) for i, (n, v, d) in enumerate(model.game_board("same", same_n=sn), 1)])
        fill(t_lad, [(i, n, v, d) for i, (n, v, d) in enumerate(model.game_board("ladder", lower_better=False), 1)])
        wins = {}
        for g in model._today(model.games.rows):
            if g["game"] == "battle_win":
                c, _ = wins.get(g["name"], (0, ""))
                wins[g["name"]] = (c + 1, g["detail"])
        fill(t_win, [(i, n, c, d) for i, (n, (c, d)) in
                     enumerate(sorted(wins.items(), key=lambda kv: -kv[1][0])[:10], 1)])
        fill(t_bdg, [(n, len(b_), ", ".join(b_)) for n, b_ in model.badges_of()])
        fill(t_rec, [(x["time"][11:16], x["name"], x["score"], MODE_NAME.get(x["game"], "대전" if x["game"] == "battle" else x["game"]))
                     for x in model.recent()])
        info_l.configure(text="키트 최고 기록: %s  ·  PC 기록 %d개  ·  칭호 %d종 중 %d종 등장%s" % (
            "-" if model.kit_best is None else model.kit_best, len(model.recs.rows), len(BADGES),
            len({x["badge"] for x in model.badges.rows}), "  ·  오늘 기록만 보는 중" if model.settings["today_only"] else ""))
        draw_graph()

    def poll():
        for k, v in vars_.items():
            nm = v.get().strip()
            if k == "solo" and nm != model.names["solo"] and model.run:
                model.reset_run()          # 사람이 바뀌면 진행 중인 게임은 새로
            model.names[k] = nm
        changed = False
        try:
            while True:
                kind, val = q.get_nowait()
                if kind == "conn":
                    conn_l.configure(text=val)
                    continue
                for e, arg in model.handle(val):
                    if e == "redraw":
                        changed = True
                    elif e == "sound" and model.settings["sound"]:
                        play(arg)
                    elif e == "count":
                        count_up(arg)
                    elif e == "toast":
                        toast(arg, ACC)
                    elif e == "badge":
                        toast("🏅 " + arg, GOOD)
                        if model.settings["sound"]:
                            root.after(900, lambda: play("badge"))
        except queue.Empty:
            pass
        if changed:
            target_v.set(model.settings["target"])
            redraw()
        root.after(50, poll)

    def on_close():
        stop.set()
        root.destroy()
    root.protocol("WM_DELETE_WINDOW", on_close)
    nb.select({"free": 0, "target": 1, "same": 2, "ladder": 3}.get(model.settings["mode"], 0))
    model.game_msg = model.mode_intro()
    root.after(100, redraw)
    poll()
    root.mainloop()


# ------------------------------------------------------------------ 점검
def selftest():
    import tempfile
    d = tempfile.mkdtemp()
    m = Model(d)
    feed = lambda lines: [e for ln in lines for e in m.handle(ln)]
    R = lambda s: "@RESULT,S,0,0,%d,%d,%d,500,0" % (s, min(5, s // 200 + 1), s)
    fails = []

    def check(cond, what):
        if not cond:
            fails.append(what)

    m.names["solo"] = "김"
    ev = feed(["@STATE,IDLE", R(455), R(98)])
    check(any(e == "badge" and "첫 딱밤" in a for e, a in ev), "first badge")
    check(m.top_scores()[0][:2] == ("김", 455), "top score")

    m.set_setting("mode", "target")
    m.set_setting("target", 300)
    ev = feed([R(300)])
    check(any("명사수" in str(a) for _, a in ev), "bullseye")
    feed([R(296)])
    check(m.game_board("target")[0][:2] == ("김", 0), "target board")

    m.set_setting("mode", "same")
    m.set_setting("same_n", 3)
    m.names["solo"] = "이"
    ev = feed([R(500), R(510), R(505)])
    check(m.game_board("same", same_n=3)[0][:2] == ("이", 10), "same spread")
    check(any("기계 손가락" in str(a) for _, a in ev), "robot badge")

    m.set_setting("mode", "ladder")
    m.names["solo"] = "박"
    feed([R(x) for x in (100, 200, 300, 400, 500, 450)])
    check(m.game_board("ladder", lower_better=False)[0][:2] == ("박", 5), "ladder steps")
    check(any(b["name"] == "박" and b["badge"] == "stairs" for b in m.badges.rows), "stairs badge")

    m.names.update(p1="A", p2="B")
    feed(["@BATTLE,START", "@BATTLE,TURN,1,1,0,0", "@RESULT,B,1,1,300,2,300,500,0",
          "@BATTLE,TURN,2,1,300,0", "@RESULT,B,2,1,100,1,100,300,0",
          "@BATTLE,TURN,1,2,300,100", "@RESULT,B,1,2,300,2,300,500,0",
          "@BATTLE,TURN,2,2,600,100", "@RESULT,B,2,2,300,2,300,500,0",
          "@BATTLE,TURN,1,3,600,400", "@RESULT,B,1,3,10,1,10,50,0",
          "@BATTLE,TURN,2,3,610,400", "@RESULT,B,2,3,900,4,900,999,0",
          "@BATTLE,END,610,1300,2", "garbage", "@RESULT,broken"])
    check(m.battle["winner"] == 2 and m.battle["tot"] == [610, 1300], "battle result")
    check(any(b["name"] == "B" and b["badge"] == "comeback" for b in m.badges.rows), "comeback badge")

    m2 = Model(d)                         # 다시 읽기
    check(len(m2.recs.rows) == len(m.recs.rows) == 19, "reload records (%d)" % len(m2.recs.rows))
    check(m2.settings["mode"] == "ladder", "settings persist")
    print("top:", m.top_scores()[:3])
    print("badges:", m.badges_of())
    print("PASS" if not fails else "FAIL: " + ", ".join(fails))
    sys.exit(0 if not fails else 1)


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
    model = Model(ROOT, "ranking_demo" if a.demo else "ranking")
    th = threading.Thread(target=(lambda: demo_reader(q, stop)) if a.demo else
                          (lambda: serial_reader(a.port, a.baud, q, stop)), daemon=True)
    th.start()
    run_gui(model, q, stop)
