# 실측 그래프 이미지 (흰 배경) — python presentation/make_chart.py
import json, os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
here = os.path.dirname(os.path.abspath(__file__))
seg = json.load(open(os.path.join(here, "hit005.json")))
plt.rcParams["font.family"] = "Malgun Gothic"
plt.rcParams["axes.unicode_minus"] = False
fig, ax = plt.subplots(figsize=(6.4, 3.6), dpi=200)
t = [a for a, _ in seg]; v = [b for _, b in seg]
ax.plot(t, v, color="black", lw=1.8, label="판의 회전 속도")
ax.axhline(2000, color="gray", ls="--", lw=1.2, label="센서 한계 2000°/s")
ax.set_xlabel("타격 후 시간 (ms)")
ax.set_ylabel("각속도 (°/s)")
ax.set_ylim(-800, 2900)
ax.set_yticks(range(-500, 2001, 500))
ax.set_xlim(t[0], t[-1])
ax.grid(axis="y", color="#dddddd", lw=0.6)
for s in ("top", "right"):
    ax.spines[s].set_visible(False)
ax.legend(frameon=False, loc="upper right", fontsize=9, ncol=2)
fig.tight_layout()
fig.savefig(os.path.join(here, "media", "chart.png"), facecolor="white")
