"""Plot independent sweeps from one session. No file outside the report is needed."""
import argparse
import csv
import json
import os
from pathlib import Path
import textwrap

from iq4af.sequence import analyze_sequence_csv

ROOT = Path(__file__).resolve().parents[2]
CACHE = ROOT/"build/iq4-next-af/plot-cache"
CACHE.mkdir(exist_ok=True, parents=True)
os.environ["MPLCONFIGDIR"] = str(CACHE)
os.environ["XDG_CACHE_HOME"] = str(CACHE)
import matplotlib
matplotlib.use("Agg")
from matplotlib import pyplot as plt
from matplotlib.ticker import PercentFormatter
from matplotlib.font_manager import FontProperties, fontManager

FONT = Path("/System/Library/Fonts/STHeiti Light.ttc")
if FONT.is_file():
    fontManager.addfont(str(FONT))
    plt.rcParams["font.family"] = [FontProperties(fname=str(FONT)).get_name(), "DejaVu Sans"]
plt.rcParams.update({"axes.unicode_minus": False, "text.parse_math": False})


def curves(folder, output):
    folder = Path(folder)
    report = json.loads((folder/"report.json").read_text(encoding="utf-8"))
    seq = report["sequence"]
    if analyze_sequence_csv(folder/"scores.csv", seq["position_tolerance"]) != seq:
        raise ValueError("CSV disagrees with session")
    with (folder/"scores.csv").open(encoding="utf-8", newline="") as stream:
        frames = {r["frame_id"]: r for r in csv.DictReader(stream)}
    sweeps = seq["bracket_sweeps"]
    if not sweeps:
        raise ValueError("no bracket data")
    output = Path(output)
    output.mkdir(parents=True, exist_ok=False)
    for offset in range(0, len(sweeps), 2):
        subset = sweeps[offset:offset+2]
        fig, axes = plt.subplots(1, len(subset), squeeze=False, figsize=(6*len(subset),4.7), dpi=150)
        fig.subplots_adjust(top=.76, bottom=.21, left=.085 if len(subset)==2 else .16, right=.965, wspace=.25)
        fig.text(.035,.923,"XF    /    独立焦点包围复核",color="#163444",size=16)
        fig.text(.96,.925,"IQ4   ·   OFFLINE",ha="right",color="#46656a",size=10)
        common = []
        fields = ("group_id", "evidence_class", "lens_id", "aperture", "lux")
        if len(subset) == 2 and subset[0]["group_id"] and all(s["reference_eligible"] for s in subset
                ) and all(subset[0][f] == subset[1][f] for f in fields):
            common = sorted({float(frames[f]["position"]) for s in subset for f in s["frame_ids"]})
        for ax, sweep in zip(axes[0], subset):
            source = {"host":"主机", "simulation":"模拟", "back":"设备记录（输入声明）"}[sweep["evidence_class"]]
            direction = "近至远" if sweep["direction"] == "near_to_far" else "远至近"
            label = textwrap.shorten(sweep["sequence_id"], width=22, placeholder="…")
            ax.set_title(f"{source}    /    {direction}    /    {label}", loc="left", pad=13, size=11, color="#163444")
            ax.tick_params(length=0, pad=7, colors="#46656a", labelsize=9)
            ax.grid(axis="y", color="#e0e9ea", linewidth=.8)
            for spine in ax.spines.values():
                spine.set_visible(False)
            if not sweep["reference_eligible"]:
                ax.axis("off")
                ax.text(.03,.6,"参考不可用",transform=ax.transAxes,color="#9b3921",size=13)
                ax.text(.03,.5,textwrap.fill(", ".join(sweep["issues"]),38),
                        transform=ax.transAxes,va="top",size=9)
                continue
            best = sweep["discrete_peak"]
            points = [frames[k] for k in sweep["frame_ids"]]
            x = [float(r["position"]) for r in points]
            y = [float(r["score"])/best["score"] for r in points]
            ax.plot(x,y,"o-",color="#077674",markersize=5,linewidth=2,zorder=3)
            ax.scatter(best["position"],1,color="#cd581f",s=60,zorder=4,edgecolor="white")
            ax.annotate(f'峰值  {best["position"]:g}',(best["position"],1),xytext=(0,11),
                        textcoords="offset points",ha="center",color="#a34511",size=10)
            ax.axhline(report["review"]["image_ratio_threshold"],linestyle="--",lw=1,color="#c07c4e")
            ax.set_ylim(0,1.18)
            ax.yaxis.set_major_formatter(PercentFormatter(1, decimals=0))
            ax.set_xlabel("焦点位置（输入刻度）", color="#46656a",labelpad=10,size=10)
            ticks = common or x
            if common:
                margin = .05*(common[-1]-common[0])
                ax.set_xlim(common[0]-margin, common[-1]+margin)
            if len(ticks) <= 12:
                ax.set_xticks(ticks)
        level = report["review"]["image_ratio_threshold"]
        fig.text(.035,.045,f"按各自离散峰归一化。虚线为图像复核门槛 {level:.0%}。位置不代表物距。",size=9,color="#46656a")
        fig.savefig(output/("sweeps-%03d.png"%(offset//2+1)))
        plt.close(fig)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--session", required=True)
    cli.add_argument("--output", required=True)
    args = cli.parse_args()
    curves(args.session, args.output)
