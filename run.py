#!/usr/bin/env python3
"""Thin wrapper so the orchestration can be started from the repository root."""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "python"))

from nes_offline.cli import main  # noqa: E402

if __name__ == "__main__":
    raise SystemExit(main())
