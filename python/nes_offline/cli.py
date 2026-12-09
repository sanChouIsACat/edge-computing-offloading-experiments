"""Command line orchestration (Python)."""

from __future__ import annotations

import argparse
from pathlib import Path

from .config import load_templates
from .experiments import run_baseline, run_gap, run_latency


def _as_bool(value: str) -> bool:
    lowered = value.lower()
    if lowered in {"true", "1", "yes", "on"}:
        return True
    if lowered in {"false", "0", "no", "off"}:
        return False
    raise argparse.ArgumentTypeError(f"invalid boolean: {value}")


def _bool_option(parser: argparse.ArgumentParser, name: str, dest: str, default: bool = False) -> None:
    parser.add_argument(name, dest=dest, nargs="?", const=True, default=default, type=_as_bool)


def _common_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--run-name", default="run")
    parser.add_argument("--template-dir", default="template")
    parser.add_argument("--output-dir", default="output")
    parser.add_argument("--kernel", default=None, help="path to the C++ kernel binary")
    return parser


def build_parser() -> argparse.ArgumentParser:
    common = _common_parser()
    parser = argparse.ArgumentParser(prog="nes_offline")
    subparsers = parser.add_subparsers(dest="command", required=True)

    baseline = subparsers.add_parser("baseline", parents=[common])
    baseline.add_argument("--baseline.c-start", dest="baseline_c_start", type=int, default=None)
    baseline.add_argument("--baseline.c-end", dest="baseline_c_end", type=int, default=None)
    baseline.add_argument("--baseline.c-step", dest="baseline_c_step", type=int, default=1)

    latency = subparsers.add_parser("latency", parents=[common])
    latency.add_argument("--latency.c-start", dest="latency_c_start", type=int, default=None)
    latency.add_argument("--latency.c-end", dest="latency_c_end", type=int, default=None)
    latency.add_argument("--latency.node-start", dest="latency_node_start", type=int, default=None)
    latency.add_argument("--latency.node-end", dest="latency_node_end", type=int, default=None)
    latency.add_argument("--latency.samples", dest="latency_samples", type=int, default=5)
    _bool_option(latency, "--latency.debug", "latency_debug")

    gap = subparsers.add_parser("gap", parents=[common])
    gap.add_argument("--gap.c-start", dest="gap_c_start", type=int, default=None)
    gap.add_argument("--gap.c-end", dest="gap_c_end", type=int, default=None)
    gap.add_argument("--gap.node-start", dest="gap_node_start", type=int, default=None)
    gap.add_argument("--gap.node-end", dest="gap_node_end", type=int, default=None)
    gap.add_argument("--gap.samples", dest="gap_samples", type=int, default=5)
    _bool_option(gap, "--gap.debug", "gap_debug")
    gap.add_argument("--gap.ilp-time-limit", dest="gap_ilp_time_limit", type=float, default=None)
    gap.add_argument("--gap.mgpa-timeout", dest="gap_mgpa_timeout", type=float, default=10.0)
    _bool_option(gap, "--gap.accept-approximate", "gap_accept_approximate", default=True)
    _bool_option(gap, "--gap.flat-output", "gap_flat_output")
    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    template_dir = Path(args.template_dir)
    output_dir = Path(args.output_dir)
    kernel_bin = Path(args.kernel) if args.kernel else None

    if args.command == "baseline":
        templates = load_templates(
            template_dir / "topology.yaml", template_dir / "specs.yaml", template_dir / "baseline_graph.yaml"
        )
        c_start = args.baseline_c_start if args.baseline_c_start is not None else templates.topology.stations
        c_end = args.baseline_c_end if args.baseline_c_end is not None else c_start
        result = run_baseline(
            templates,
            args.run_name,
            c_start,
            c_end,
            args.baseline_c_step,
            output_dir,
            kernel_bin=kernel_bin,
        )
        print(f"baseline experiment written to {result['experiment_dir']}")
        for row in result["summary"]:
            print(
                f"  stations={row['stations']} algorithm={row['algorithm']} status={row['status']} "
                f"raw={row['raw_score']} normalized={row['normalized_score']}"
            )
        return 0

    if args.command == "latency":
        templates = load_templates(
            template_dir / "topology.yaml", template_dir / "specs.yaml", template_dir / "latency_graph.yaml"
        )
        c_start = args.latency_c_start if args.latency_c_start is not None else templates.topology.stations
        c_end = args.latency_c_end if args.latency_c_end is not None else c_start
        node_start = args.latency_node_start if args.latency_node_start is not None else templates.graph.nodes
        node_end = args.latency_node_end if args.latency_node_end is not None else node_start
        result = run_latency(
            templates,
            args.run_name,
            c_start,
            c_end,
            node_start,
            node_end,
            args.latency_samples,
            args.latency_debug,
            output_dir,
            kernel_bin=kernel_bin,
        )
        print(f"latency experiment written to {result['experiment_dir']}")
        return 0

    templates = load_templates(
        template_dir / "topology.yaml", template_dir / "specs.yaml", template_dir / "gap_graph.yaml"
    )
    c_start = args.gap_c_start if args.gap_c_start is not None else templates.topology.stations
    c_end = args.gap_c_end if args.gap_c_end is not None else c_start
    node_start = args.gap_node_start if args.gap_node_start is not None else templates.graph.nodes
    node_end = args.gap_node_end if args.gap_node_end is not None else node_start
    result = run_gap(
        templates,
        args.run_name,
        c_start,
        c_end,
        node_start,
        node_end,
        args.gap_samples,
        args.gap_debug,
        output_dir,
        kernel_bin=kernel_bin,
        ilp_time_limit_s=args.gap_ilp_time_limit,
        accept_approximate=args.gap_accept_approximate,
        mgpa_timeout=args.gap_mgpa_timeout,
        flat_output=args.gap_flat_output,
    )
    print(f"gap experiment written to {result['experiment_dir']}")
    return 0
