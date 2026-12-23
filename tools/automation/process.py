"""The tool refusal type and the build parallelism shared by build and launch entry points."""

from __future__ import annotations

import os


class ToolError(RuntimeError):
    """An actionable refusal at a tool boundary."""


def cpu_jobs() -> int:
    """Build parallelism: the caller's limit (a build queue's), else the affinity mask, so a cgroup-limited host is not
    oversubscribed."""
    limit = os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "")
    if limit.isdecimal() and int(limit) > 0:
        return int(limit)
    if hasattr(os, "sched_getaffinity"):
        return max(1, len(os.sched_getaffinity(0)))
    return max(1, os.cpu_count() or 1)
