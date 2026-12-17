"""Summarize a saved IQ4P91 trace. No camera access or device configuration."""
import argparse
from hashlib import sha256
import json
from pathlib import Path

COLUMNS = "slot begin_us cost_us khz cpu_read cpu_status cores busy_permille wait_permille valid busy ext_valid ext_busy uncertain changed ticks".split()


def ranks(values):
    v = sorted(values)
    return (
        dict(
            n=len(v),
            p50=v[(len(v) * 50 - 1) // 100],
            p95=v[(len(v) * 95 - 1) // 100],
            maximum=v[-1],
        )
        if v
        else dict(n=0)
    )


def report(data):
    lines = data.decode("ascii").strip().splitlines()
    if not lines or len(lines) > 32:
        raise ValueError("missing or oversized trace")
    marker, start, count, cancel = lines.pop().split()
    start = int(start)
    if (
        marker != "IQ4P91"
        or start <= 0
        or len(lines) != int(count)
        or cancel not in ("0", "1")
    ):
        raise ValueError("invalid completion record")
    rows = []
    for line in lines:
        r = dict(zip(COLUMNS, map(int, line.split()), strict=True))
        if (
            min(r.values()) < 0
            or r["slot"] > 30
            or (r["begin_us"] - start) // 1000000 != r["slot"]
        ):
            raise ValueError("invalid timestamps")
        if rows and (
            r["slot"] <= rows[-1]["slot"]
            or r["begin_us"] < rows[-1]["begin_us"] + rows[-1]["cost_us"]
        ):
            raise ValueError("out of order samples")
        if (
            r["busy"] & ~r["valid"]
            or r["valid"] > 1023
            or r["ext_valid"] & ~43
            or (r["ext_busy"] | r["changed"]) & ~43
            or (r["ext_valid"] | r["uncertain"]) != 63
            or r["ext_valid"] & r["uncertain"]
            or r["busy_permille"] + r["wait_permille"] > 1000
        ):
            raise ValueError("invalid sample bits")
        rows.append(r)
    if rows and not rows[0]["cpu_status"]:
        raise ValueError("missing initial CPU baseline")
    good = [r for r in rows if not r["cpu_read"] and not r["cpu_status"] and r["ticks"]]
    mask = lambda key, bit: [r["slot"] for r in rows if r[key] & bit]
    return dict(
        sha256=sha256(data).hexdigest(),
        start_us=start,
        rows=len(rows),
        cancelled=cancel == "1",
        complete=cancel == "0" and len(rows) == 31,
        missing_slots=sorted(set(range(31)) - {r["slot"] for r in rows}),
        span_us=rows[-1]["begin_us"] - rows[0]["begin_us"] if rows else None,
        khz=sorted({r["khz"] for r in rows if r["khz"]}),
        cost_us=ranks(r["cost_us"] for r in rows),
        busy_permille=ranks(r["busy_permille"] for r in good),
        iowait_permille=ranks(r["wait_permille"] for r in good),
        full_native_slots=[r["slot"] for r in rows if r["valid"] == 1023],
        card_busy=dict(sd=mask("busy", 256), cfexpress=mask("busy", 512)),
        transitions={
            k: mask("changed", n)
            for k, n in [("card", 1), ("render", 2), ("merge", 8), ("eye", 32)]
        },
        power_watts=None,
        energy_joules=None,
        physical_shutter_time=None,
    )


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("trace", type=Path, help="Local IQ4P91 text file")
    args = cli.parse_args()
    try:
        print(json.dumps(report(args.trace.read_bytes()), indent=2))
    except (ValueError, OSError) as error:
        cli.error(str(error))


if __name__ == "__main__":
    main()
