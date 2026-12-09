"""Process-pool execution of independent C++ kernel calls."""

from __future__ import annotations

import os
from concurrent.futures import ProcessPoolExecutor, as_completed
from dataclasses import dataclass
from pathlib import Path

from .kernel import KernelResult, run_kernel


@dataclass(frozen=True)
class KernelTask:
    key: tuple
    instance_dir: Path
    output_dir: Path
    algorithm: str
    timeout: float
    time_limit: float | None = None
    mip_gap: float | None = None


@dataclass
class TaskOutcome:
    task: KernelTask
    result: KernelResult | None
    error: str | None = None


def worker_count() -> int:
    configured = os.environ.get("NES_WORKERS")
    if configured:
        try:
            return max(1, int(configured))
        except ValueError:
            pass
    return max(1, min(8, os.cpu_count() or 1))


def _execute(task: KernelTask) -> TaskOutcome:
    try:
        result = run_kernel(
            task.instance_dir,
            task.output_dir,
            task.algorithm,
            timeout=task.timeout,
            time_limit=task.time_limit,
            mip_gap=task.mip_gap,
        )
        return TaskOutcome(task=task, result=result)
    except Exception as exception:  # noqa: BLE001 - the orchestrator records NA
        return TaskOutcome(task=task, result=None, error=str(exception))


def run_tasks(tasks: list[KernelTask]) -> dict[tuple[tuple, str], TaskOutcome]:
    if not tasks:
        return {}
    outcomes: dict[tuple[tuple, str], TaskOutcome] = {}
    workers = worker_count()
    if workers == 1 or len(tasks) == 1:
        for task in tasks:
            outcomes[(task.key, task.algorithm)] = _execute(task)
        return outcomes

    with ProcessPoolExecutor(max_workers=workers) as pool:
        futures = {pool.submit(_execute, task): task for task in tasks}
        for future in as_completed(futures):
            task = futures[future]
            try:
                outcome = future.result()
            except Exception as exception:  # noqa: BLE001 - worker crash is NA
                outcome = TaskOutcome(task=task, result=None, error=str(exception))
            outcomes[(outcome.task.key, outcome.task.algorithm)] = outcome
    return outcomes
