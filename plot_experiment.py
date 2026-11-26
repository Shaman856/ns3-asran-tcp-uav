#!/usr/bin/env python3
"""
plot_experiment.py — Plot metrics from wired and wireless static simulations.

Reads CSV results and generates graphs for each metric with one line per TCP variant.

Usage:
  # Plot all metrics varying one parameter (others held at default)
  python3 plot_experiment.py --type wired --vary nNodes
  python3 plot_experiment.py --type wired --vary nFlows
  python3 plot_experiment.py --type wired --vary packetsPerSec
  python3 plot_experiment.py --type wireless --vary nNodes
  python3 plot_experiment.py --type wireless --vary coverageMultiplier

  # Generate ALL graphs for a simulation type
  python3 plot_experiment.py --type wired --all
  python3 plot_experiment.py --type wireless --all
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

# ── Configuration ──

VARIANT_STYLE = {
    "TcpNewReno":  {"color": "#1f77b4", "marker": "^", "label": "TCP-NewReno"},
    "TcpAsran":    {"color": "#d62728", "marker": "o", "label": "ASRAN"},
    "TcpAsranV2":  {"color": "#2ca02c", "marker": "s", "label": "ASRAN-v2"},
}

# Default values (must match simulation defaults)
DEFAULTS = {
    "nNodes": "20",
    "nFlows": "10",
    "packetsPerSec": "100",
    "coverageMultiplier": "1",
}

WIRED_METRICS = [
    ("throughput_mbps",  "Network Throughput",    "Throughput (Mbps)"),
    ("avg_delay_ms",     "End-to-End Delay",      "Average Delay (ms)"),
    ("delivery_ratio",   "Packet Delivery Ratio", "Delivery Ratio"),
    ("drop_ratio",       "Packet Drop Ratio",     "Drop Ratio"),
]

WIRELESS_METRICS = WIRED_METRICS + [
    ("energy_joules",    "Energy Consumption",    "Energy (Joules)"),
]

PARAM_LABELS = {
    "nNodes":             "Number of Nodes",
    "nFlows":             "Number of Flows",
    "packetsPerSec":      "Packets per Second",
    "coverageMultiplier": "Coverage Area Multiplier",
}

WIRED_PARAMS = ["nNodes", "nFlows", "packetsPerSec"]
WIRELESS_PARAMS = ["nNodes", "nFlows", "packetsPerSec", "coverageMultiplier"]


def read_csv(filepath):
    """Read CSV and return list of row dicts."""
    rows = []
    with open(filepath, "r") as f:
        reader = csv.DictReader(f)
        for row in reader:
            rows.append(row)
    return rows


def filter_rows(rows, vary_param, sim_type):
    """Filter rows where all non-varied parameters are at default values."""
    filtered = []
    params = WIRED_PARAMS if sim_type == "wired" else WIRELESS_PARAMS

    for row in rows:
        keep = True
        for param in params:
            if param == vary_param:
                continue
            if param in row and row[param] != DEFAULTS.get(param, ""):
                keep = False
                break
        if keep:
            filtered.append(row)
    return filtered


def plot_metric(rows, vary_param, metric_col, title, ylabel, output_path, sim_type):
    """Plot one metric vs varied parameter with lines per TCP variant."""
    # Group by variant
    variants = {}
    for row in rows:
        variant = row["tcp_variant"]
        if variant not in variants:
            variants[variant] = {"x": [], "y": []}
        try:
            x_val = float(row[vary_param])
            y_val = float(row[metric_col])
            variants[variant]["x"].append(x_val)
            variants[variant]["y"].append(y_val)
        except (ValueError, KeyError):
            continue

    if not variants:
        print(f"  WARNING: No data for {metric_col} vs {vary_param}")
        return

    fig, ax = plt.subplots(figsize=(8, 5))

    for variant_name in ["TcpNewReno", "TcpAsran", "TcpAsranV2"]:
        if variant_name not in variants:
            continue
        data = variants[variant_name]
        if not data["x"]:
            continue

        # Sort by x
        pairs = sorted(zip(data["x"], data["y"]))
        xs = [p[0] for p in pairs]
        ys = [p[1] for p in pairs]

        style = VARIANT_STYLE.get(variant_name, {
            "color": "gray", "marker": "x", "label": variant_name
        })
        ax.plot(xs, ys,
                color=style["color"],
                marker=style["marker"],
                markersize=6,
                linewidth=1.5,
                label=style["label"])

    ax.set_xlabel(PARAM_LABELS.get(vary_param, vary_param), fontsize=12)
    ax.set_ylabel(ylabel, fontsize=12)
    ax.set_title(title, fontsize=13)
    ax.legend(fontsize=10)
    ax.grid(True, alpha=0.3, linestyle=":")

    # Set x-ticks to actual data values
    all_x = set()
    for v in variants.values():
        all_x.update(v["x"])
    if all_x:
        ax.set_xticks(sorted(all_x))

    fig.tight_layout()
    fig.savefig(output_path, dpi=200, bbox_inches="tight")
    plt.close(fig)
    print(f"  Saved: {output_path}")


def generate_plots(sim_type, vary_param, data_dir):
    """Generate all metric plots for a given parameter variation."""
    if sim_type == "wired":
        csv_file = os.path.join(data_dir, "wired-results.csv")
        metrics = WIRED_METRICS
    else:
        csv_file = os.path.join(data_dir, "wireless-static-results.csv")
        metrics = WIRELESS_METRICS

    if not os.path.isfile(csv_file):
        print(f"ERROR: {csv_file} not found. Run the simulations first.", file=sys.stderr)
        sys.exit(1)

    rows = read_csv(csv_file)
    filtered = filter_rows(rows, vary_param, sim_type)

    if not filtered:
        print(f"  WARNING: No data found for varying {vary_param} "
              f"(with other params at defaults). Skipping.")
        return

    print(f"\n  Plotting {sim_type} — vary {vary_param} ({len(filtered)} data points)")

    for metric_col, title_suffix, ylabel in metrics:
        full_title = f"{title_suffix} vs {PARAM_LABELS.get(vary_param, vary_param)}\n({sim_type})"
        filename = f"{sim_type}-{metric_col}-vs-{vary_param}.png"
        output_path = os.path.join(data_dir, filename)
        plot_metric(filtered, vary_param, metric_col, full_title, ylabel,
                    output_path, sim_type)


def main():
    parser = argparse.ArgumentParser(
        description="Plot experiment results from wired/wireless simulations")
    parser.add_argument("--type", choices=["wired", "wireless"], required=True,
                        help="Simulation type")
    parser.add_argument("--vary", default=None,
                        help="Parameter to vary (nNodes, nFlows, packetsPerSec, coverageMultiplier)")
    parser.add_argument("--all", action="store_true",
                        help="Generate all graphs for the simulation type")
    parser.add_argument("--dir", default="scratch/asran-output",
                        help="Directory containing CSV files")
    args = parser.parse_args()

    if not HAS_MPL:
        print("ERROR: matplotlib not installed. Install with: pip install matplotlib",
              file=sys.stderr)
        sys.exit(1)

    if args.all:
        params = WIRED_PARAMS if args.type == "wired" else WIRELESS_PARAMS
        for param in params:
            generate_plots(args.type, param, args.dir)
        print(f"\n  All {args.type} plots generated in {args.dir}/")
    elif args.vary:
        generate_plots(args.type, args.vary, args.dir)
    else:
        print("ERROR: Specify --vary <param> or --all", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()