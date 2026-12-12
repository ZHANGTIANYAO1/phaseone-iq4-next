#!/usr/bin/env python3
"""Offline IQ4 AF utilities. No hardware commands."""
import argparse
import json
import sys
from pathlib import Path


def backend(name):
    if name == "numpy":
        return {}
    from iq4af.native import build_native
    available = build_native(Path(__file__).resolve().parents[2]/"build/iq4-next-af/native/cli")
    if name not in available:
        raise ValueError("backend unavailable on this host: " + name)
    return {"kernel": available[name]}


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    # The independent analyzers run on Python 3.8+ without numpy.
    if argv[:1] == ["sequence"]:
        from iq4af.sequence import main as sequence
        return sequence(argv[1:])
    if argv[:1] == ["latency"]:
        from iq4af.latency import main as latency
        return latency(argv[1:])
    parser = argparse.ArgumentParser(description="XF / IQ4 对焦离线分析")
    sub = parser.add_subparsers(dest="command", required=True)
    score = sub.add_parser("score", help="按固定传感器区域评分一张已解码图")
    score.add_argument("--input", required=True)
    score.add_argument("--profile", required=True)
    score.add_argument("--output", required=True, help="新建 JSON 文件")
    batch = sub.add_parser("session", help="评分、校验包围峰并核对试验事件")
    batch.add_argument("--profile", required=True)
    batch.add_argument("--frames", required=True)
    batch.add_argument("--events")
    batch.add_argument("--position-tolerance", type=float, required=True, help="位置允许偏差，使用输入刻度")
    batch.add_argument("--image-ratio", type=float, required=True, help="相对独立包围峰的图像分数下限")
    batch.add_argument("--max-drift", type=float, default=.10, help="相位均值允许的相对偏差")
    batch.add_argument("--output", required=True, help="新建结果目录")
    demo = sub.add_parser("demo", help="生成已知峰值的模拟图像与事件并复核")
    demo.add_argument("--output", required=True, help="新建模拟目录")
    reference = sub.add_parser("reference", help="用同向重复包围评估固定靶，单独输出候选判读")
    reference.add_argument("--profile", required=True)
    reference.add_argument("--frames", required=True)
    reference.add_argument("--position-tolerance", type=float, required=True)
    reference.add_argument("--output", required=True, help="新建 JSON 报告文件")
    windows = sub.add_parser("windows", help="按镜头安定记录和光学曝光区间验证实时取景帧")
    windows.add_argument("--input", required=True)
    windows.add_argument("--output", required=True)
    for cmd in (score, batch, demo):
        cmd.add_argument("--backend", choices=["numpy", "scalar", "neon"], default="numpy")
        cmd.add_argument("--reader", choices=["map", "pread"], default="map")
    sub.add_parser("sequence", help="只分析已有评分 CSV")
    sub.add_parser("latency", help="只分析事件 CSV")
    args = parser.parse_args(argv)
    try:
        path = Path(args.output)
        if args.command == "windows":
            from iq4af.windows import run as check_windows
            result = check_windows(args.input, path)
            print(json.dumps({k: result[k] for k in ("n_steps", "eligible_prefix", "series_eligible", "issue_counts")}))
            return 0
        from iq4af.session import run, score_path, write_json
        from iq4af.sharpness import digest, load_profile
        if args.command == "reference":
            from iq4af.reference import analyze
            result = analyze(args.profile, args.frames, args.position_tolerance)
            write_json(path, result)
            for group in result["groups"]:
                print(json.dumps(dict(group_id=group["conditions"]["group_id"],
                                      reason=group["reference"].get("reason"), **group["counts"])))
            return 0
        kwargs = dict(backend(args.backend), reader=args.reader)
        if args.command == "score":
            profile = load_profile(args.profile)
            result = dict(profile=profile, profile_sha256=digest(args.profile),
                          input=str(Path(args.input).resolve()), evidence_class="host",
                          physical_hardware_tested=False, backend=args.backend, reader=args.reader,
                          **score_path(args.input, profile, **kwargs))
            write_json(path, result)
            print(json.dumps({k: result[k] for k in ("valid", "score", "issues")}))
            return 0
        if args.command == "demo":
            from iq4af.simulate import generate
            generate(path)
            result = run(path/"profile.json", path/"frames.csv", path/"analysis", 1., .90,
                         events=path/"events.csv", **kwargs)
        else:
            result = run(args.profile, args.frames, path, args.position_tolerance, args.image_ratio,
                         args.events, args.max_drift, **kwargs)
        print(json.dumps(dict(result["sequence"]["counts"], image_separation=result["separation"]["counts"])))
    except (ValueError, OSError, RuntimeError) as exc:
        parser.exit(2, "error: " + str(exc) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
