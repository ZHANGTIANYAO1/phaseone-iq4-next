"""Draw the two reference sweeps from the bundled synthetic XF demo."""
import argparse
import csv
from pathlib import Path


def render(source):
    series = {"near_to_far": [], "far_to_near": []}
    with source.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            if row["role"] == "bracket" and row["valid"] == "True":
                if row["evidence_class"] != "simulation":
                    raise ValueError("this figure is for the synthetic demo only")
                series[row["direction"]].append(
                    (int(row["position"]), float(row["score"]))
                )
    for start, sweep in enumerate(series.values(), 1):
        sweep.sort()
        if [p for p, _ in sweep] != list(range(start, start + 9)) or any(
            not 0 <= value <= 30000 for _, value in sweep
        ):
            raise ValueError("expected the two reference sweeps from af.py demo")

    def x(p):
        return 111 + (p - 1) * 108

    def y(value):
        return 310 - 210 * value / 30000

    svg = [
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1152 400" width="1152" height="400" role="img" aria-labelledby="title">',
        '<title id="title">Simulated XF focus scores by lens position, two reference sweeps</title>',
        '<rect width="1152" height="400" rx="20" fill="#0d1c2c"/>',
        '<g font-family="Helvetica Neue,Arial,sans-serif" font-size="21" fill="#c2d5df">',
        '<text x="42" y="53" fill="#fafaf9" font-size="28" font-weight="bold">Focus score</text>',
        '<text x="246" y="52" fill="#a6bdce" letter-spacing="2" font-size="17">SIMULATION</text>',
        '<text x="697" y="52">Near to far</text><text x="949" y="52">Far to near</text>',
    ]
    for v in (0, 10000, 20000, 30000):
        label = f"{v // 1000}k" if v else "0"
        svg.extend(
            [
                f'<path stroke="#304455" d="M100 {y(v)} H1094"/>',
                f'<text x="80" y="{y(v)+7}" text-anchor="end">{label}</text>',
            ]
        )
    for p in range(1, 11):
        svg.append(f'<text x="{x(p)}" y="344" text-anchor="middle">{p}</text>')
    svg.append(
        '<text x="596" y="382" text-anchor="middle" fill="#9cb7cc">Lens position</text>'
    )
    for i, sweep in enumerate(series.values()):
        color = ("#60e4cf", "#ffb286")[i]
        dash = ' stroke-dasharray="11 7"' if i else ""
        pts = [(x(p), round(y(score), 2)) for p, score in sweep]
        line = " ".join(f"{a},{b}" for a, b in pts)
        key = 650 + 252 * i
        svg.extend(
            [
                f'<g stroke="{color}" stroke-width="4" fill="#0d1c2c">',
                f'<polyline fill="none" points="{line}"{dash}/>',
                f'<path d="M{key-29} 45h58"{dash}/>',
            ]
        )
        for a, b in [*pts, (key, 45)]:
            if i:
                svg.append(f'<path d="M{a} {b-8}l8 8 -8 8 -8 -8Z"/>')
            else:
                svg.append(f'<circle cx="{a}" cy="{b}" r="6.5"/>')
        svg.append("</g>")
    svg.append("</g></svg>")
    return "\n".join(svg) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scores", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_text(render(args.scores), encoding="utf-8")
