#!/usr/bin/env python3
"""
Show the readings logged on the SD card of the energy display.

Put the SD card in the computer and give the energy folder on it:

  python3 tools/plot_history.py /media/$USER/SDCARD/energy --list
  python3 tools/plot_history.py /media/$USER/SDCARD/energy -r 4 --days 2
  python3 tools/plot_history.py /media/$USER/SDCARD/energy -r 20 -r 21 -r 22 --out voltage.png

Without matplotlib (pip install matplotlib) the min, mean and max of each
reading are printed instead of a graph.

This file is part of the VSCP (https://www.vscp.org)
The MIT License (MIT)
Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
"""

import argparse
import csv
import datetime
import glob
import os
import time


def read_log(folder, since):
    header, rows = None, []
    for path in sorted(glob.glob(os.path.join(folder, "*.csv"))):
        with open(path, newline="") as f:
            reader = csv.reader(f)
            for row in reader:
                if not row or not row[0].isdigit():
                    header = header or row
                    continue
                if int(row[0]) >= since:
                    rows.append(row)
    return header, rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folder", help="energy folder on the SD card")
    ap.add_argument("-r", "--reading", type=int, action="append", help="reading 0-25 (more than one is allowed)")
    ap.add_argument("--days", type=float, default=1, help="days back from the newest row (default 1)")
    ap.add_argument("--out", help="save the graph to this file instead of showing it")
    ap.add_argument("--list", action="store_true", help="list the readings")
    args = ap.parse_args()

    header, rows = read_log(args.folder, 0)
    if not header or not rows:
        raise SystemExit(f"No log rows in {args.folder}")
    names = header[2:]
    if args.list:
        for i, name in enumerate(names):
            print(f"{i:2}  {name}")
        return

    newest = int(rows[-1][0])
    rows = [r for r in rows if int(r[0]) >= newest - args.days * 86400]
    readings = args.reading or [4]
    times = [datetime.datetime.fromtimestamp(int(r[0])) for r in rows]

    series = {}
    for ch in readings:
        series[ch] = [float(r[ch + 2]) if len(r) > ch + 2 and r[ch + 2] else None for r in rows]

    try:
        import matplotlib
        if args.out:
            matplotlib.use("Agg")  # No window
        import matplotlib.pyplot as plt
    except ImportError:
        for ch, values in series.items():
            v = [x for x in values if x is not None]
            if v:
                print(f"{names[ch]}: min {min(v):.3f} mean {sum(v) / len(v):.3f} max {max(v):.3f} ({len(v)} rows)")
            else:
                print(f"{names[ch]}: no values")
        return

    fig, ax = plt.subplots(figsize=(10, 5))
    for ch, values in series.items():
        ax.plot(times, [float("nan") if v is None else v for v in values], label=names[ch])
    ax.set_title(f"VSCP energy display log, {time.strftime('%Y-%m-%d', time.localtime(newest))}")
    ax.grid(True, alpha=0.3)
    ax.legend()
    fig.autofmt_xdate()
    if args.out:
        fig.savefig(args.out, dpi=120)
        print(f"Saved {args.out}")
    else:
        plt.show()


if __name__ == "__main__":
    main()
