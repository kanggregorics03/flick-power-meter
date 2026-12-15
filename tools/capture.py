"""
딱밤 측정기 데이터 수집기 (펌웨어 데이터 수집 모드 전용)

키트: SW3 = RUN, SW2를 누른 채 리셋 → FND "dAtA"
PC  : python tools/capture.py                 (COM5, 115200bps)
      버튼 조작 없이 계속 기록. 판만 치면 타격마다 한 줄씩 나온다
      python tools/capture.py --label 홍길동    (요약에 이름표 달기)
      python tools/capture.py --analyze data/sessions/xxx.csv   (저장된 기록 다시 분석)
      python tools/capture.py --selftest        (키트 없이 파서·분석 점검)

저장
  data/sessions/<시각>.csv     연속 원시 기록 (seq, t_ms, gx, gy, gz 원시값)  ※ 커서 git 제외
  data/hits/<시각>_hitNNN.csv  타격 하나: 시작 200ms 전 ~ 끝, °/s 단위
  data/hits_summary.csv        타격마다 한 줄 (점수 공식 설계용 특징값)

특징값 (main = 그 타격에서 가장 많이 돈 축, dir = 그 축의 부호 방향)
  peak_dps      dir 방향 최대 각속도 (포화되면 약 1998)
  sat_ms        main 축이 센서 한계(±2000°/s)에 붙어 있던 시간
  sat_span_ms   처음 포화 ~ 마지막으로 2000 아래로 내려온 순간
  above1000_ms / above1500_ms   그 각속도 이상이던 시간
  rise_ms       100°/s 넘은 순간 ~ 최대(또는 첫 포화)
  top_ms        100°/s 넘은 순간 ~ 각속도가 0이 되는 순간 (판이 가장 높이 올라감)
  angle_deg     그때까지 돈 각도 (∫ω dt, 포화 구간은 2000으로 계산되므로 하한값)
  off_axis      다른 두 축 최대 / main 축 최대 (비틀림 정도, 작을수록 깔끔)
  lost          그 타격 중 빠진 샘플 수 (0이어야 믿을 수 있음)
"""
import argparse
import csv
import datetime as dt
import os
import struct
import sys
import time

LSB_PER_DPS = 16.4
SAT_RAW = 32760          # 이 이상이면 포화로 봄 (센서 최대 32767)
HIT_START_DPS = 100
HIT_END_DPS = 30
HIT_END_MS = 300
PRE_MS = 200
OFFSET_INIT = 500        # 처음 0.5초로 영점
QUIET_DPS = 10           # 이보다 조용할 때만 영점을 천천히 따라감

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data")
AXES = "XYZ"
SUMMARY_FIELDS = ["time", "label", "hit", "axis", "peak_dps", "sat_ms", "sat_span_ms",
                  "above1000_ms", "above1500_ms", "rise_ms", "top_ms", "angle_deg",
                  "off_axis", "lost", "file"]


# ---------------------------------------------------------------- 프레임 해석
class FrameParser:
    """A5 5A type len payload xor"""

    def __init__(self):
        self.buf = bytearray()
        self.bad = 0

    def feed(self, data):
        self.buf += data
        out = []
        b = self.buf
        i = 0
        while True:
            j = b.find(b"\xA5\x5A", i)
            if j < 0:
                i = max(len(b) - 1, i)
                break
            if len(b) < j + 4:
                i = j
                break
            typ, ln = b[j + 2], b[j + 3]
            end = j + 4 + ln + 1
            if len(b) < end:
                i = j
                break
            payload = bytes(b[j + 4:j + 4 + ln])
            x = typ ^ ln
            for c in payload:
                x ^= c
            if x == b[end - 1] and typ in (0x42, 0x48, 0x54, 0x52):
                out.append((chr(typ), payload))
                i = end
            else:
                self.bad += 1
                i = j + 1
        del b[:i]
        return out


# ---------------------------------------------------------------- 타격 분석
def analyze_hit(rows, dt=1):
    """rows: [(t_ms, [dx, dy, dz] dps, [sx, sy, sz] 포화여부, lost)]"""
    # main 축 = 크기 적분이 가장 큰 축
    tot = [sum(abs(r[1][a]) for r in rows) for a in range(3)]
    ax = max(range(3), key=lambda a: tot[a])
    peak_pos = max(r[1][ax] for r in rows)
    peak_neg = -min(r[1][ax] for r in rows)
    sign = 1 if peak_pos >= peak_neg else -1
    w = [r[1][ax] * sign for r in rows]
    sat = [r[2][ax] and r[1][ax] * sign > 0 for r in rows]
    t = [r[0] for r in rows]

    start = next(i for i, v in enumerate(w) if v >= HIT_START_DPS)
    peak = max(w)
    i_peak = w.index(peak)
    sat_idx = [i for i, s in enumerate(sat) if s]
    first_sat = sat_idx[0] if sat_idx else None
    rise_end = first_sat if first_sat is not None else i_peak

    top = None
    for i in range(i_peak, len(w)):
        if w[i] <= 0:
            top = i
            break
    angle = 0.0
    for i in range(start, (top if top is not None else len(w))):
        angle += max(w[i], 0) * dt / 1000.0

    sat_span = 0
    if sat_idx:
        last_hi = max(i for i, v in enumerate(w) if v >= 1990)
        sat_span = t[last_hi] - t[first_sat] + dt

    others = max(max(abs(r[1][a]) for r in rows) for a in range(3) if a != ax)
    return {
        "axis": AXES[ax] + ("+" if sign > 0 else "-"),
        "peak_dps": round(peak),
        "sat_ms": len(sat_idx) * dt,
        "sat_span_ms": sat_span,
        "above1000_ms": sum(1 for v in w if v >= 1000) * dt,
        "above1500_ms": sum(1 for v in w if v >= 1500) * dt,
        "rise_ms": t[rise_end] - t[start],
        "top_ms": (t[top] - t[start]) if top is not None else "",
        "angle_deg": round(angle, 1),
        "off_axis": round(others / peak, 2) if peak > 0 else "",
        "lost": sum(r[3] for r in rows),
    }


class HitDetector:
    def __init__(self, label, stamp, save=True):
        self.label = label
        self.stamp = stamp
        self.save = save
        self.offset = None
        self.init = []
        self.pre = []
        self.cur = None
        self.quiet_ms = 0
        self.n = 0
        self.results = []
        self.dt = 1              # 샘플 간격 ms (키트 'H' 프레임으로 정해짐)

    def sample(self, t_ms, raw, lost=0):
        if self.offset is None:
            self.init.append(raw)
            if len(self.init) >= OFFSET_INIT // self.dt:
                self.offset = [sum(r[a] for r in self.init) / len(self.init) for a in range(3)]
                print("zero offset raw X=%.0f Y=%.0f Z=%.0f" % tuple(self.offset))
            return
        d = [(raw[a] - self.offset[a]) / LSB_PER_DPS for a in range(3)]
        s = [raw[a] >= SAT_RAW or raw[a] <= -SAT_RAW for a in range(3)]
        row = (t_ms, d, s, lost)
        big = max(abs(v) for v in d)

        if self.cur is None:
            if big < QUIET_DPS:          # 가만히 있을 때 영점 천천히 따라가기
                self.offset = [self.offset[a] * 0.999 + raw[a] * 0.001 for a in range(3)]
            self.pre.append(row)
            if len(self.pre) > PRE_MS // self.dt:
                self.pre.pop(0)
            if big >= HIT_START_DPS:
                self.cur = self.pre[:]
                self.pre = []
                self.quiet_ms = 0
        else:
            self.cur.append(row)
            self.quiet_ms = self.quiet_ms + self.dt if big < HIT_END_DPS else 0
            if self.quiet_ms >= HIT_END_MS or len(self.cur) > 10000 // self.dt:
                self.finish()

    def finish(self):
        rows, self.cur = self.cur, None
        self.n += 1
        r = analyze_hit(rows, self.dt)
        fname = ""
        if self.save:
            os.makedirs(os.path.join(ROOT, "hits"), exist_ok=True)
            fname = "%s_hit%03d.csv" % (self.stamp, self.n)
            t0 = rows[0][0]
            with open(os.path.join(ROOT, "hits", fname), "w", newline="") as f:
                wr = csv.writer(f)
                wr.writerow(["t_ms", "gx_dps", "gy_dps", "gz_dps", "sat_x", "sat_y", "sat_z", "lost"])
                for t, d, s, lost in rows:
                    wr.writerow([t - t0, "%.1f" % d[0], "%.1f" % d[1], "%.1f" % d[2],
                                 int(s[0]), int(s[1]), int(s[2]), lost])
            summ = os.path.join(ROOT, "hits_summary.csv")
            new = not os.path.exists(summ)
            with open(summ, "a", newline="", encoding="utf-8") as f:
                wr = csv.DictWriter(f, fieldnames=SUMMARY_FIELDS)
                if new:
                    wr.writeheader()
                wr.writerow(dict(r, time=dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
                                 label=self.label, hit=self.n, file=fname))
        self.results.append(r)
        print("HIT #%d  %s  peak %4d  sat %3dms  span %3dms  >1500 %3dms  >1000 %3dms  "
              "rise %2dms  top %sms  angle %s  off-axis %s%s" % (
                  self.n, r["axis"], r["peak_dps"], r["sat_ms"], r["sat_span_ms"],
                  r["above1500_ms"], r["above1000_ms"], r["rise_ms"], r["top_ms"],
                  r["angle_deg"], r["off_axis"], "  LOST %d" % r["lost"] if r["lost"] else ""))
        sys.stdout.flush()


# ---------------------------------------------------------------- 실행
def unpack_batch(p):
    """'B' 프레임 → (첫 seq, [(gx, gy, gz), ...])"""
    seq, n = struct.unpack("<HB", p[:3])
    return seq, [struct.unpack(">hhh", p[3 + 6 * i:9 + 6 * i]) for i in range(n)]


def live(port, baud, label):
    import serial
    stamp = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
    os.makedirs(os.path.join(ROOT, "sessions"), exist_ok=True)
    raw_path = os.path.join(ROOT, "sessions", stamp + ".csv")
    raw_f = open(raw_path, "w", newline="")
    raw_w = csv.writer(raw_f)
    raw_w.writerow(["seq", "t_ms", "gx", "gy", "gz"])
    det = HitDetector(label, stamp)
    parser = FrameParser()
    print("recording to", os.path.normpath(raw_path))
    print("kit: SW3=RUN, hold SW2 and press reset. Ctrl+C to stop.")

    last_seq = None
    t_ms = 0
    total = lost_total = 0
    s = None
    boot = True          # 키트가 부팅하며 38400bps 글자로 점검 결과를 보낸 뒤 바꿈
    line = b""
    while True:
        try:
            if s is None:
                s = serial.Serial(port, 38400 if boot else baud, timeout=0.1)
                print("[port open %d bps]" % s.baudrate)
            data = s.read(4096)
            if boot:
                line += data
                while b"\n" in line:
                    ln, line = line.split(b"\n", 1)
                    txt = ln.decode("ascii", "replace").strip()
                    if txt:
                        print("[kit boot] " + txt)
                    if "switching UART" in txt:
                        s.close()
                        s = None
                        boot = False
                        line = b""
                        break
                continue
        except KeyboardInterrupt:
            break
        except Exception as e:           # 키트 전원 off 등 → 다시 연결
            print("[port error: %s, reconnecting]" % e)
            try:
                s.close()
            except Exception:
                pass
            s = None
            boot = True
            time.sleep(1)
            continue
        for typ, p in parser.feed(data):
            if typ == "T":
                print("[kit] " + p.decode("ascii", "replace"))
            elif typ == "R":
                print("[kit] FIFO overflow -> reset")
            elif typ == "H":
                period, mode = p[0], chr(p[1])
                print("[kit] mode %s, sample every %d ms" % ("FIFO" if mode == "F" else "direct read", period))
                if det.cur is not None:
                    det.finish()
                det.dt = period
                det.offset, det.init, det.pre = None, [], []
                last_seq = None
            elif typ == "B":
                seq0, samples = unpack_batch(p)
                for k, (gx, gy, gz) in enumerate(samples):
                    seq = (seq0 + k) & 0xFFFF
                    lost = 0
                    if last_seq is not None:
                        gap = (seq - last_seq) & 0xFFFF
                        if gap == 0 or gap > 30000:  # 키트 리셋으로 seq가 처음부터
                            print("[kit restarted]")
                            if det.cur is not None:
                                det.finish()
                            det.offset, det.init, det.pre = None, [], []
                            gap = 1
                        lost = gap - 1
                    last_seq = seq
                    t_ms += det.dt * (1 + lost)
                    total += 1
                    lost_total += lost
                    raw_w.writerow([seq, t_ms, gx, gy, gz])
                    det.sample(t_ms, (gx, gy, gz), lost)
    raw_f.close()
    print("samples %d, lost %d, bad frames %d, hits %d" % (total, lost_total, parser.bad, det.n))


def analyze_file(path, label):
    stamp = os.path.splitext(os.path.basename(path))[0] + "_re"
    det = HitDetector(label, stamp, save=False)
    last = None
    with open(path) as f:
        rows = list(csv.DictReader(f))
    if len(rows) > 1:
        det.dt = max(int(rows[1]["t_ms"]) - int(rows[0]["t_ms"]), 1)
    for row in rows:
        seq = int(row["seq"])
        lost = 0 if last is None else max(((seq - last) & 0xFFFF) - 1, 0)
        last = seq
        det.sample(int(row["t_ms"]), (int(row["gx"]), int(row["gy"]), int(row["gz"])), lost)


def selftest():
    """가짜 타격(포화 30ms 포함)을 프레임으로 만들어 파서·분석을 점검"""
    import math
    frames = bytearray()

    def frame(typ, payload):
        x = typ ^ len(payload)
        for c in payload:
            x ^= c
        return bytes([0xA5, 0x5A, typ, len(payload)]) + payload + bytes([x])

    sig = []
    for i in range(1000):                     # 정지
        sig.append((20, -15, 5))
    for i in range(400):                      # Y+ 방향 타격: 0.01초 만에 3000°/s, 감쇠
        w = 3000 * min(i / 10, 1) - 9 * i if i < 400 else 0
        w = max(w, -300)
        raw = int(w * LSB_PER_DPS)
        sig.append((int(80 * math.sin(i / 7)), max(min(raw, 32767), -32768), 30))
    for i in range(600):
        sig.append((20, -15, 5))
    frames += frame(0x48, bytes([1, ord("F")]))
    frames += frame(0x54, b"selftest")
    for seq0 in range(0, len(sig), 5):
        n = 5
        if seq0 == 1200:
            continue                          # 프레임 하나(5샘플) 빠뜨림
        body = b"".join(struct.pack(">hhh", *g) for g in sig[seq0:seq0 + n])
        frames += frame(0x42, struct.pack("<HB", seq0, n) + body)
    frames[5000] ^= 0xFF                      # 깨진 바이트 하나

    p = FrameParser()
    det = HitDetector("selftest", "selftest", save=False)
    got = []
    last = None
    t = 0
    for k in range(0, len(frames), 777):      # 조각내서 넣기
        for typ, pl in p.feed(bytes(frames[k:k + 777])):
            if typ == "B":
                seq0, samples = unpack_batch(pl)
                for i, g in enumerate(samples):
                    seq = seq0 + i
                    lost = 0 if last is None else ((seq - last) & 0xFFFF) - 1
                    last = seq
                    t += 1 + lost
                    got.append(seq)
                    det.sample(t, g, lost)
    r = det.results[0] if det.results else None
    ok = (len(det.results) == 1 and r["axis"] == "Y+" and r["sat_ms"] > 0
          and p.bad >= 1 and len(sig) - 15 <= len(got) <= len(sig) - 5)
    print("frames ok %d/%d, bad %d ->" % (len(got), len(sig), p.bad), "PASS" if ok else "FAIL")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="COM5")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--label", default="")
    ap.add_argument("--analyze")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        selftest()
    elif a.analyze:
        analyze_file(a.analyze, a.label)
    else:
        live(a.port, a.baud, a.label)
