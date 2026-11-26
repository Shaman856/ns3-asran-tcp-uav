#!/usr/bin/env python3
"""
plot_comparison.py — Compare TCP variants (Figure 8 reproduction)

Reads throughput and summary CSVs from --dir (default: scratch/asran-output).
Supports 2 or 3 TCP variants for flexible comparison.

Usage:
  python3 plot_comparison.py --outage off --swap single --variants TcpNewReno TcpAsran
  python3 plot_comparison.py --outage on  --swap none   --variants TcpNewReno TcpAsran TcpAsranV2
  python3 plot_comparison.py --outage off --swap double --variants TcpNewReno TcpAsranV2
"""

import argparse
import os
import sys
import csv

try:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    HAS_MPL = True
except ImportError:
    HAS_MPL = False


# ── Plot styling per variant ──

VARIANT_STYLE = {
    "TcpNewReno": {
        "color": "#1f77b4", "linewidth": 1.0, "linestyle": "--",
        "marker": "^", "markersize": 3, "label": "TCP-NewReno", "zorder": 2,
    },
    "TcpAsran": {
        "color": "#d62728", "linewidth": 1.2, "linestyle": "-",
        "marker": "o", "markersize": 3, "label": "ASRAN", "zorder": 3,
    },
    "TcpAsranV2": {
        "color": "#2ca02c", "linewidth": 1.2, "linestyle": "-",
        "marker": "s", "markersize": 3, "label": "ASRAN-v2", "zorder": 4,
    },
}


def read_throughput_csv(filepath):
    """Return (times[], throughputs[]) from a per-second throughput CSV."""
    times, tputs = [], []
    with open(filepath, "r") as f:
        reader = csv.DictReader(f)
        for row in reader:
            times.append(float(row["time_s"]))
            tputs.append(float(row["throughput_mbps"]))
    return times, tputs


def read_summary_csv(filepath):
    """Return a dict from the summary CSV."""
    with open(filepath, "r") as f:
        reader = csv.DictReader(f)
        for row in reader:
            return dict(row)
    return {}


def mean(vals):
    return sum(vals) / len(vals) if vals else 0.0


def std_dev(vals):
    if len(vals) < 2:
        return 0.0
    m = mean(vals)
    return (sum((x - m) ** 2 for x in vals) / (len(vals) - 1)) ** 0.5


def jains_fairness(values):
    """Jain's fairness index for N values."""
    n = len(values)
    if n == 0:
        return 0.0
    s = sum(values)
    ss = sum(v ** 2 for v in values)
    return (s ** 2) / (n * ss) if ss > 0 else 0.0


def shift_to_zero(times):
    """Shift times so first sample is at 0."""
    if not times:
        return times
    t0 = times[0]
    return [t - t0 for t in times]


def main():
    parser = argparse.ArgumentParser(
        description="Compare TCP variants — ASRAN vs NewReno (Figure 8)")
    parser.add_argument("--dir", default="scratch/asran-output",
                        help="Directory containing CSV files")
    parser.add_argument("--outage", choices=["on", "off"], default="off",
                        help="Outage model status (default: off)")
    parser.add_argument("--swap", choices=["single", "double", "none"],
                        default="single", help="Swap mode (default: single)")
    parser.add_argument("--variants", nargs="+",
                        default=["TcpNewReno", "TcpAsran"],
                        help="TCP variants to compare (default: TcpNewReno TcpAsran)")
    args = parser.parse_args()

    d = args.dir
    swap_map = {"single": "single-swap", "double": "double-swap", "none": "no-swap"}
    swap_tag = swap_map[args.swap]
    outage_tag = f"outage-{args.outage}"

    # ── Build file paths and check existence ──

    variant_data = {}

    for variant in args.variants:
        suffix = f"{variant}-{outage_tag}-{swap_tag}"
        tp_path = os.path.join(d, f"throughput-{suffix}.csv")
        sum_path = os.path.join(d, f"summary-{suffix}.csv")

        for f in [tp_path, sum_path]:
            if not os.path.isfile(f):
                print(f"ERROR: {f} not found.", file=sys.stderr)
                print(f"Run the simulation first:", file=sys.stderr)
                outage_flag = str(args.outage == "on").lower()
                swap1_flag = str(args.swap != "none").lower()
                swap2_flag = str(args.swap == "double").lower()
                print(f'  ./ns3 run "asran_simulation --tcpVariant={variant} '
                      f'--outageEnabled={outage_flag} '
                      f'--swap1Enabled={swap1_flag} '
                      f'--swap2Enabled={swap2_flag}"', file=sys.stderr)
                sys.exit(1)

        times, tputs = read_throughput_csv(tp_path)
        summary = read_summary_csv(sum_path)
        variant_data[variant] = {
            "times": shift_to_zero(times),
            "tputs": tputs,
            "summary": summary,
        }

    # ── Compute stats ──

    stats = {}
    for variant in args.variants:
        vd = variant_data[variant]
        avg = float(vd["summary"].get("avg_throughput_mbps", 0))
        m = mean(vd["tputs"])
        sd = std_dev(vd["tputs"])
        stats[variant] = {"avg": avg, "mean": m, "std": sd, "samples": len(vd["tputs"])}

    # ── Print comparison table ──

    W = 60 + 14 * (len(args.variants) - 2)
    nr = "TcpNewReno"
    nr_avg = stats.get(nr, {}).get("avg", 0)

    print()
    print("=" * W)
    title_parts = [VARIANT_STYLE.get(v, {}).get("label", v) for v in args.variants]
    print(f"  {' vs '.join(title_parts)} — Throughput Comparison")
    print(f"  (outage={args.outage}, swap={args.swap})")
    print("=" * W)

    # Header
    header = f"  {'Metric':<28s}"
    for v in args.variants:
        label = VARIANT_STYLE.get(v, {}).get("label", v)
        header += f" {label:>12s}"
    print(header)

    divider = f"  {'-'*28}"
    for _ in args.variants:
        divider += f" {'-'*12}"
    print(divider)

    # Rows
    for metric, key in [("Avg Throughput (Mbps)", "avg"),
                        ("Mean 1s bins (Mbps)", "mean"),
                        ("Std Deviation (Mbps)", "std"),
                        ("Samples", "samples")]:
        row = f"  {metric:<28s}"
        for v in args.variants:
            val = stats[v][key]
            if key == "samples":
                row += f" {int(val):12d}"
            else:
                row += f" {val:12.3f}"
        print(row)

    # Improvements
    print()
    if nr in stats and nr_avg > 0:
        for v in args.variants:
            if v == nr:
                continue
            label = VARIANT_STYLE.get(v, {}).get("label", v)
            imp = ((stats[v]["avg"] - nr_avg) / nr_avg) * 100
            print(f"  {label} vs NewReno : {imp:+.2f}%")

    # Cross-comparison if both ASRAN types present
    if "TcpAsran" in stats and "TcpAsranV2" in stats:
        ar_avg = stats["TcpAsran"]["avg"]
        v2_avg = stats["TcpAsranV2"]["avg"]
        if ar_avg > 0:
            imp = ((v2_avg - ar_avg) / ar_avg) * 100
            print(f"  ASRAN-v2 vs ASRAN  : {imp:+.2f}%")

    # Jain's fairness
    all_avgs = [stats[v]["avg"] for v in args.variants]
    jfi = jains_fairness(all_avgs)
    print(f"\n  Jain's Fairness   : {jfi:.4f}")
    print(f"  Paper targets     : +13.4%, JFI=0.996")
    print("=" * W)

    # ── Generate plot ──

    if not HAS_MPL:
        print("\n  matplotlib not installed — skipping plot.")
        print("  Install with: pip install matplotlib")
        return

    fig, ax = plt.subplots(figsize=(8, 4.5))

    for variant in args.variants:
        vd = variant_data[variant]
        style = VARIANT_STYLE.get(variant, {
            "color": "gray", "linewidth": 1.0, "linestyle": "-",
            "marker": "x", "markersize": 3, "label": variant, "zorder": 1,
        })
        ax.plot(vd["times"], vd["tputs"],
                color=style["color"],
                linewidth=style["linewidth"],
                linestyle=style["linestyle"],
                marker=style["marker"],
                markersize=style["markersize"],
                label=style["label"],
                zorder=style["zorder"])

    ax.set_xlabel("Time (second)", fontsize=12)
    ax.set_ylabel("Throughput (Mbits/sec)", fontsize=12)
    ax.set_xlim(left=0)
    ax.set_ylim(bottom=0)
    ax.legend(loc="upper right", fontsize=10)
    ax.grid(True, alpha=0.3, linestyle=":")

    variant_labels = [VARIANT_STYLE.get(v, {}).get("label", v) for v in args.variants]
    ax.set_title(f"Throughput Fluctuation — {' vs '.join(variant_labels)}\n"
                 f"(outage={args.outage}, swap={args.swap})",
                 fontsize=11)

    outfile = os.path.join(d, f"comparison-{outage_tag}-{swap_tag}.png")
    fig.tight_layout()
    fig.savefig(outfile, dpi=200, bbox_inches="tight")
    plt.close(fig)

    print(f"\n  Plot saved to: {outfile}")


if __name__ == "__main__":
    main()