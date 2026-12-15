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

이름은 '졸린 수달'처럼 랜덤으로 붙고, Space(다음 사람)로 바꾸거나 이름을 눌러 직접 쓴다.
그 밖에: 칭호(업적), 개인 최고 갱신 알림, 등급별 랜덤 멘트, PC 효과음(키트 부저는 꺼져 있음).
단축키: Space 다음 사람 · 1~4 게임 · M 효과음 · Ctrl+R 기록 초기화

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

ADJ = ["졸린", "배고픈", "수상한", "용감한", "소심한", "화난", "신난", "느긋한", "엉뚱한", "까칠한",
       "말랑한", "시끄러운", "부지런한", "억울한", "당당한", "수줍은", "심심한", "똑똑한", "멍때리는", "날쌘",
       "깐깐한", "철없는", "잠꾸러기", "눈치없는", "의욕넘치는"]
ANIMAL = ["수달", "판다", "햄스터", "너구리", "펭귄", "고슴도치", "다람쥐", "오리", "거북이", "알파카",
          "미어캣", "카피바라", "코알라", "고양이", "강아지", "문어", "두더지", "부엉이", "물개", "라마"]


def random_name(taken=()):
    """'졸린 수달' 같은 이름. taken 에 있는 이름은 피함"""
    n = ""
    for _ in range(60):
        n = "%s %s" % (random.choice(ADJ), random.choice(ANIMAL))
        if n not in taken:
            break
    return n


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
        self.view = "solo"            # 화면: solo / battle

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
                    ev.append(("idle", None))
                elif p[1] == "COUNTDOWN":
                    who = self.turn_name() + " " if self.battle and not self.battle["done"] else ""
                    self.state = "%s준비… %s" % (who, p[2] if len(p) > 2 else "")
                    ev.append(("sound", "count"))
                    ev.append(("cd", p[2] if len(p) > 2 else ""))
                elif p[1] == "MEASURE":
                    self.state = "지금 때리세요!"
                    ev.append(("sound", "go"))
                    ev.append(("cd", "딱!"))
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
            self.view = "battle"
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
        battle = bool(mode == "B" and self.battle and 1 <= pl <= 2)
        self.view = "battle" if battle else "solo"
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
        if pb and not battle:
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
    from tkinter import messagebox, simpledialog

    BG, CARD, LINE, FG, SUB, ACC = "#14151a", "#1f2128", "#2e313a", "#f4f4f5", "#8b8f98", "#ffc93c"
    GC = {1: "#6fa8ff", 2: "#5cd68b", 3: "#ffc93c", 4: "#ff8a3d", 5: "#ff4d6d"}   # 등급 색
    MEDAL = {1: "#ffc93c", 2: "#c9ced6", 3: "#d08a4a"}
    F = "맑은 고딕"
    root = tk.Tk()
    root.title("딱밤 측정기")
    K = max(0.6, min(1.4, root.winfo_screenheight() / 1000))
    z = lambda n: max(8, int(round(n * K)))
    root.geometry("%dx%d" % (min(1280, root.winfo_screenwidth() - 40), min(800, root.winfo_screenheight() - 80)))
    try:
        root.state("zoomed")
    except tk.TclError:
        pass
    root.configure(bg=BG)

    def L(parent, size, bold=False, fg=FG, **kw):
        kw.setdefault("bg", parent["bg"])
        return tk.Label(parent, fg=fg, font=(F, z(size), "bold" if bold else "normal"), **kw)

    def Btn(parent, text, cmd, size=11, primary=False):
        b = L(parent, size, True, fg=BG if primary else FG, bg=ACC if primary else LINE, text=text,
              padx=z(14), pady=z(5), cursor="hand2")
        b.bind("<Button-1>", lambda e: cmd())
        return b

    # 이름: 처음엔 랜덤으로
    taken = lambda: {r["name"] for r in model.recs.rows}
    for k in ("solo", "p1", "p2"):
        model.names[k] = random_name(taken() | set(model.names.values()))

    # ---------------- 머리줄: 제목 · 게임 고르기 · 연결 상태
    head = tk.Frame(root, bg=BG)
    head.pack(fill="x", padx=z(32), pady=(z(20), z(4)))
    L(head, 20, True, text="딱밤 측정기").pack(side="left")
    pills_f = tk.Frame(head, bg=BG)
    pills_f.pack(side="left", padx=z(36))
    pills = {}
    for key, text in MODES:
        b = L(pills_f, 12, True, text=text, padx=z(16), pady=z(6), cursor="hand2")
        b.pack(side="left", padx=z(3))
        b.bind("<Button-1>", lambda e, k=key: set_mode(k))
        pills[key] = b
    conn_l = L(head, 10, fg=SUB)
    conn_l.pack(side="right")
    dot = tk.Canvas(head, width=z(12), height=z(12), bg=BG, highlightthickness=0)
    dot.pack(side="right", padx=z(6))

    body = tk.Frame(root, bg=BG)
    body.pack(fill="both", expand=True, padx=z(32), pady=z(12))
    board = tk.Frame(body, bg=CARD, width=int(root.winfo_screenwidth() * 0.3))
    board.pack(side="right", fill="y")
    board.pack_propagate(False)
    stage = tk.Frame(body, bg=BG)
    stage.pack(side="left", fill="both", expand=True, padx=(0, z(32)))

    foot = L(root, 10, fg=SUB, anchor="w",
             text="Space 다음 사람   ·   1~4 게임 바꾸기   ·   M 효과음 켜기/끄기   ·   Ctrl+R 기록 초기화")
    foot.pack(fill="x", padx=z(32), pady=(0, z(12)))

    # ---------------- 혼자 도전 화면
    solo = tk.Frame(stage, bg=BG)
    L(solo, 11, fg=SUB, text="지금 도전자").pack(anchor="w")
    nrow = tk.Frame(solo, bg=BG)
    nrow.pack(fill="x")
    name_l = L(nrow, 28, True, cursor="hand2")
    name_l.pack(side="left")
    name_l.bind("<Button-1>", lambda e: edit_name("solo"))
    Btn(nrow, "다음 사람", lambda: next_person(), primary=True).pack(side="left", padx=(z(24), z(6)))
    Btn(nrow, "이름 쓰기", lambda: edit_name("solo")).pack(side="left")
    opt = tk.Frame(solo, bg=BG)              # 게임마다 바뀌는 설정 줄
    opt.pack(fill="x", pady=(z(14), 0))

    tk.Frame(solo, bg=BG).pack(fill="both", expand=True)       # 위아래 여백을 똑같이 → 가운데 정렬
    big = L(solo, 130, True, fg=LINE, text="0")
    big.pack(pady=(z(4), 0))
    grade_l = L(solo, 22, True, text=" ")
    grade_l.pack()
    gauge = tk.Canvas(solo, height=z(34), bg=BG, highlightthickness=0)
    gauge.pack(fill="x", pady=(z(18), z(10)))
    msg_l = L(solo, 15, fg=SUB, text=" ")
    msg_l.pack()
    tk.Frame(solo, bg=BG).pack(fill="both", expand=True)

    # ---------------- 2인 대전 화면
    vs = tk.Frame(stage, bg=BG)
    L(vs, 11, fg=SUB, text="2인 대전 · 번갈아 3번씩, 합계가 큰 사람이 이김").pack(anchor="w")
    vsrow = tk.Frame(vs, bg=BG)
    tk.Frame(vs, bg=BG).pack(fill="both", expand=True)
    vsrow.pack(fill="x", pady=z(16))
    pc = []
    for i in range(2):
        if i == 1:
            L(vsrow, 30, True, fg=SUB, text="VS").pack(side="left", padx=z(20))
        c = tk.Frame(vsrow, bg=CARD, padx=z(20), pady=z(18))
        c.pack(side="left", fill="x", expand=True)
        nm = L(c, 20, True, cursor="hand2")
        nm.pack(anchor="w")
        nm.bind("<Button-1>", lambda e, k="p%d" % (i + 1): edit_name(k))
        rr = tk.Frame(c, bg=CARD)
        rr.pack(fill="x", pady=z(10))
        rounds = []
        for r in range(3):
            f = tk.Frame(rr, bg=CARD)
            f.pack(side="left", expand=True)
            L(f, 10, fg=SUB, text="%d회" % (r + 1)).pack()
            v = L(f, 22, True, text="-")
            v.pack()
            rounds.append(v)
        tot = L(c, 64, True, fg=ACC, text="0")
        tot.pack(pady=(z(10), 0))
        pc.append({"card": c, "name": nm, "rounds": rounds, "tot": tot})
    vs_msg = L(vs, 24, True, fg=ACC, text=" ")
    vs_msg.pack(pady=z(6))
    tk.Frame(vs, bg=BG).pack(fill="both", expand=True)

    # ---------------- 오른쪽 랭킹
    pad = dict(padx=z(22))
    board_t = L(board, 17, True, anchor="w")
    board_t.pack(fill="x", pady=(z(20), 0), **pad)
    board_s = L(board, 10, fg=SUB, anchor="w")
    board_s.pack(fill="x", **pad)
    rows_f = tk.Frame(board, bg=CARD)
    rows_f.pack(fill="x", pady=(z(12), 0), **pad)
    rows = []
    for i in range(10):
        f = tk.Frame(rows_f, bg=CARD)
        f.pack(fill="x", pady=z(1))
        rk = L(f, 13, True, width=3, anchor="w")
        rk.pack(side="left")
        nm = L(f, 13, anchor="w")
        nm.pack(side="left", fill="x", expand=True)
        v = L(f, 14, True, anchor="e")
        v.pack(side="right")
        rows.append((f, rk, nm, v))
    king_l = L(board, 11, fg=ACC, anchor="w")
    king_l.pack(side="bottom", fill="x", pady=(0, z(18)), **pad)
    recent_f = tk.Frame(board, bg=CARD)
    recent_f.pack(side="bottom", fill="x", pady=(0, z(8)), **pad)
    L(board, 10, fg=SUB, anchor="w", text="방금 친 점수").pack(side="bottom", fill="x", **pad)

    toast_l = L(root, 15, True, fg=BG, bg=ACC, padx=z(24), pady=z(8))

    # ---------------- 동작
    def set_name(k, nm):
        nm = nm.strip()[:12] or random_name(taken())
        if k == "solo" and nm != model.names["solo"] and model.run:
            model.reset_run()
        model.names[k] = nm
        b = model.battle
        if k in ("p1", "p2") and b and not b["done"]:
            b["names"][int(k[1]) - 1] = nm
        redraw()

    def edit_name(k):
        nm = simpledialog.askstring("이름", "이름을 적어 주세요 (비우면 랜덤)", initialvalue=model.names[k], parent=root)
        if nm is not None:
            set_name(k, nm)

    def next_person():
        if model.view == "battle":
            for k in ("p1", "p2"):
                model.names[k] = random_name(taken() | set(model.names.values()))
            b = model.battle
            if b and not b["done"]:
                b["names"] = [model.names["p1"], model.names["p2"]]
            redraw()
        else:
            set_name("solo", random_name(taken() | {model.names["solo"]}))
            big.configure(text="0", fg=LINE)
            grade_l.configure(text=" ")
            model.last = None
            draw_gauge(0)

    def set_mode(k):
        model.set_setting("mode", k)
        model.view = "solo"
        build_opt()
        redraw()

    def toggle_sound():
        model.set_setting("sound", not model.settings["sound"])
        toast("효과음 " + ("켬" if model.settings["sound"] else "끔"), LINE)

    def do_reset():
        if messagebox.askyesno("기록 초기화", "PC의 랭킹·게임·칭호 기록을 모두 지울까요?\n(파일은 .bak.csv 로 백업됩니다)"):
            model.reset_all()
            redraw()

    def build_opt():
        for w in opt.winfo_children():
            w.destroy()
        m = model.settings["mode"]
        if m == "target":
            L(opt, 13, fg=SUB, text="목표").pack(side="left")
            tl = L(opt, 26, True, fg=FG, text=str(model.settings["target"]))
            tl.pack(side="left", padx=(z(10), z(16)))

            def bump(d):
                model.set_setting("target", max(1, min(999, model.settings["target"] + d)))
                model.game_msg = model.mode_intro()
                tl.configure(text=str(model.settings["target"]))
                redraw()

            def rnd():
                model.new_target()
                tl.configure(text=str(model.settings["target"]))
                redraw()
            for t, d in (("-50", -50), ("-10", -10), ("+10", 10), ("+50", 50)):
                Btn(opt, t, lambda d=d: bump(d), size=10).pack(side="left", padx=z(2))
            Btn(opt, "랜덤", rnd, size=10, primary=True).pack(side="left", padx=(z(10), z(2)))
            ab = L(opt, 10, True, cursor="hand2", padx=z(12), pady=z(5))
            ab.pack(side="left", padx=z(10))

            def paint_auto():
                on = model.settings.get("auto_random")
                ab.configure(text="칠 때마다 새 목표  " + ("ON" if on else "OFF"), bg=ACC if on else LINE, fg=BG if on else SUB)

            def flip(e):
                model.set_setting("auto_random", not model.settings.get("auto_random"))
                paint_auto()
            ab.bind("<Button-1>", flip)
            paint_auto()
            opt.target_l = tl
        elif m == "same":
            L(opt, 13, fg=SUB, text="몇 번?").pack(side="left", padx=(0, z(10)))
            for n in range(2, 6):
                on = n == int(model.settings["same_n"])
                b = L(opt, 13, True, text=" %d " % n, bg=ACC if on else LINE, fg=BG if on else FG,
                      padx=z(10), pady=z(3), cursor="hand2")
                b.pack(side="left", padx=z(3))
                b.bind("<Button-1>", lambda e, n=n: (model.set_setting("same_n", n), build_opt(), redraw()))
        else:
            L(opt, 13, fg=SUB, text="세게 칠수록 높은 점수" if m == "free" else "앞 점수보다 높게 계속, 몇 단까지 갈까?").pack(side="left")

    def draw_gauge(score, grade=None):
        gauge.update_idletasks()
        w, h = gauge.winfo_width() or 600, int(gauge.cget("height"))
        gauge.delete("all")
        gauge.create_rectangle(0, h * 0.25, w, h * 0.75, fill=CARD, outline="")
        if score > 0:
            g = grade or min(5, score // 200 + 1)
            gauge.create_rectangle(0, h * 0.25, w * min(score, 999) / 999, h * 0.75, fill=GC[g], outline="")
        for i in range(1, 5):                       # 등급 경계
            x = w * i * 200 / 999
            gauge.create_line(x, h * 0.25, x, h * 0.75, fill=BG, width=2)
        if model.settings["mode"] == "target" and model.view == "solo":
            x = w * model.settings["target"] / 999
            gauge.create_line(x, 0, x, h, fill=FG, width=3)

    anim = {"id": None}

    def count_up(target, grade, t0=None):
        if anim["id"]:
            root.after_cancel(anim["id"])
        t0 = t0 or time.time()
        k = min(1.0, (time.time() - t0) / 0.9)
        v = int(target * (1 - (1 - k) ** 3))
        big.configure(text=str(v), fg=GC.get(grade, ACC))
        draw_gauge(v, grade)
        if k < 1:
            anim["id"] = root.after(25, lambda: count_up(target, grade, t0))
        else:
            anim["id"] = None

    def countdown(txt):
        if anim["id"]:
            root.after_cancel(anim["id"])
            anim["id"] = None
        if model.view == "battle":
            vs_msg.configure(text="%s  %s" % (model.turn_name(), txt), fg=ACC if txt == "딱!" else FG)
            return
        big.configure(text=txt, fg=ACC if txt == "딱!" else FG)
        grade_l.configure(text=" ")
        draw_gauge(0)

    toast_q = []

    def toast(msg, color=ACC):
        toast_q.append((msg, color))
        if len(toast_q) == 1:
            show_toast()

    def show_toast():
        if not toast_q:
            toast_l.place_forget()
            return
        msg, color = toast_q[0]
        toast_l.configure(text=msg, bg=color, fg=BG if color != LINE else FG)
        toast_l.place(relx=0.35, rely=0.86, anchor="center")
        toast_l.lift()

        def nxt():
            toast_q.pop(0)
            show_toast()
        root.after(2600, nxt)

    def fill_board(title, sub, items):
        """items: (이름, 값 글자, 설명)"""
        board_t.configure(text=title)
        board_s.configure(text=sub)
        cur = {model.names["solo"]} if model.view == "solo" else {model.names["p1"], model.names["p2"]}
        for i, (f, rk, nm, v) in enumerate(rows):
            if i < len(items):
                n, val, _ = items[i]
                hi = n in cur
                bg = LINE if hi else CARD
                for wdg in (f, rk, nm, v):
                    wdg.configure(bg=bg)
                rk.configure(text=str(i + 1), fg=MEDAL.get(i + 1, SUB))
                nm.configure(text=n, fg=FG)
                v.configure(text=val, fg=ACC if i == 0 else FG)
            else:
                for wdg in (f, rk, nm, v):
                    wdg.configure(bg=CARD)
                rk.configure(text="")
                nm.configure(text="아직 기록 없음" if i == 0 else "", fg=SUB)
                v.configure(text="")

    def redraw():
        m = model.settings["mode"]
        for k, b in pills.items():
            on = k == m and model.view == "solo"
            b.configure(bg=ACC if on else BG, fg=BG if on else SUB)
        if model.view == "battle":
            solo.pack_forget()
            vs.pack(fill="both", expand=True)
        else:
            vs.pack_forget()
            solo.pack(fill="both", expand=True)
        name_l.configure(text=model.names["solo"])
        r = model.last
        if r and model.view == "solo" and not anim["id"]:
            g = int(r["grade"])
            big.configure(text=str(r["score"]), fg=GC.get(g, ACC))
            draw_gauge(int(r["score"]), g)
        if r and model.view == "solo":
            g = int(r["grade"])
            tags = ("   개인 최고!" if r.get("pb") else "") + ("   키트 신기록!" if r.get("newbest") else "")
            grade_l.configure(text="%s%s" % (GRADE_MSG.get(g, ""), tags), fg=GC.get(g, FG))
        elif not r:
            draw_gauge(0)
        msg = model.game_msg or model.mode_intro()
        if r and m == "free" and model.view == "solo":
            msg = "%s   (각도 %s°)" % (r["comment"], r["angle"])
        msg_l.configure(text=msg, fg=FG if r else SUB)
        if hasattr(opt, "target_l") and m == "target":
            try:
                opt.target_l.configure(text=str(model.settings["target"]))
            except tk.TclError:
                pass

        b = model.battle
        for i, p in enumerate(pc):
            nm = (b["names"][i] if b else model.names["p%d" % (i + 1)])
            turn = b and not b["done"] and b["turn"][0] == i + 1
            win = b and b["done"] and b["winner"] == i + 1
            p["name"].configure(text=nm + ("  차례!" if turn else "") + ("  승리" if win else ""),
                                fg=ACC if (turn or win) else FG)
            for rd in range(3):
                v = b["rounds"][i][rd] if b else None
                p["rounds"][rd].configure(text="-" if v is None else str(v))
            p["tot"].configure(text=str(b["tot"][i]) if b else "0")
        if b and b["done"]:
            vs_msg.configure(text=("%s 승리!" % b["names"][b["winner"] - 1]) if b["winner"] else "무승부!", fg=ACC)
        elif b and not b["done"] and all(v is None for v in b["rounds"][0] + b["rounds"][1]):
            vs_msg.configure(text="%s 차례 — 키트에서 SW1" % model.turn_name(), fg=FG)

        if model.view == "battle":
            wins = {}
            for g in model.games.rows:
                if g["game"] == "battle_win":
                    wins[g["name"]] = wins.get(g["name"], 0) + 1
            fill_board("대전 승리 랭킹", "많이 이긴 순", [(n, "%d승" % c, "") for n, c in
                                                     sorted(wins.items(), key=lambda kv: -kv[1])[:10]])
        elif m == "target":
            fill_board("목표 맞추기 랭킹", "목표와 차이가 작은 순",
                       [(n, "±%d" % v, d) for n, v, d in model.game_board("target")])
        elif m == "same":
            sn = model.settings["same_n"]
            fill_board("똑같이 %d번 랭킹" % sn, "가장 센 것과 가장 약한 것의 차이가 작은 순",
                       [(n, "±%d" % v, d) for n, v, d in model.game_board("same", same_n=sn)])
        elif m == "ladder":
            fill_board("점점 세게 랭킹", "몇 단까지 올라갔나",
                       [(n, "%d단" % v, d) for n, v, d in model.game_board("ladder", lower_better=False)])
        else:
            fill_board("최고 점수 랭킹", "한 사람당 가장 높은 점수",
                       [(n, str(s), "") for n, s, g, c in model.top_scores()])

        for w in recent_f.winfo_children():
            w.destroy()
        for x in model.recent(8):
            g = int(x["grade"] or 1)
            L(recent_f, 11, True, text=x["score"], fg=BG, bg=GC.get(g, SUB), padx=z(6), pady=z(1)).pack(side="left", padx=z(2))
        king = model.today_king()
        king_l.configure(text="오늘의 딱밤왕  %s  %d점" % king if king else "오늘 첫 딱밤을 기다리는 중")

    def poll():
        changed = False
        try:
            while True:
                kind, val = q.get_nowait()
                if kind == "conn":
                    ok = "연결됨" in val or "데모" in val
                    conn_l.configure(text=val)
                    dot.delete("all")
                    dot.create_oval(1, 1, z(11), z(11), fill="#5cd68b" if ok else "#ff4d6d", outline="")
                    continue
                for e, arg in model.handle(val):
                    if e == "redraw":
                        changed = True
                    elif e == "sound" and model.settings["sound"]:
                        play(arg)
                    elif e == "cd":
                        countdown(arg)
                    elif e == "idle":
                        if big.cget("text") in ("1", "2", "3", "딱!"):     # 안 치고 끝남
                            big.configure(text="0", fg=LINE)
                            msg_l.configure(text="시간 초과! 다시 SW1")
                    elif e == "count" and model.view == "solo":
                        count_up(arg, model.last["grade"] if model.last else None)
                    elif e == "count":
                        vs_msg.configure(text="%s  %d점" % (model.last["name"], arg), fg=GC.get(model.last["grade"], ACC))
                    elif e == "toast":
                        toast(arg, ACC)
                    elif e == "badge":
                        toast(arg, "#5cd68b")
                        if model.settings["sound"]:
                            root.after(900, lambda: play("badge"))
        except queue.Empty:
            pass
        if changed:
            redraw()
        root.after(40, poll)

    def on_close():
        stop.set()
        root.destroy()

    def key(e):
        if isinstance(root.focus_get(), tk.Entry):
            return
        if e.keysym == "space":
            next_person()
        elif e.char in "1234" and e.char:
            set_mode(MODES[int(e.char) - 1][0])
        elif e.char in ("m", "M", "ㅡ"):
            toggle_sound()
    root.bind("<Key>", key)
    root.bind("<Control-r>", lambda e: do_reset())
    root.protocol("WM_DELETE_WINDOW", on_close)
    model.game_msg = model.mode_intro()
    build_opt()
    root.after(150, redraw)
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
