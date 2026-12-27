"""Summarize the recorded fixed camera windows, excluding captures and relocations."""
from itertools import islice
import json
import os
from pathlib import Path
import re
import numpy as np

out = Path(__file__).resolve().parents[2]/"Saved/Montana/BullLake"
log = (out/"Profile.log").read_text(encoding="utf-8", errors="replace")
name = re.search(r"Capture Ended.*[/\\](Profile\(\d+_\d+\)\.csv)", log)
if not name or log.count("taken with size: 2560 x 1600") != 4:
    raise RuntimeError("Expected a complete 2560x1600 route")
path = Path(os.environ["LOCALAPPDATA"])/"UnrealEngine/5.9/Saved/Profiling/CSV"/name[1]
with path.open(encoding="utf-8-sig") as f:
    # UE's events can contain literal quotes. Only read numeric columns from frame rows.
    headers = f.readline().strip().split(",")
    rows = [line.strip().split(",") for line in islice(f, 3140)]
if len(rows) < 3140:
    raise ValueError("Truncated profile")

summary = {"csv": path.name}
for view, start, end in [("walk", 400, 1040), ("west", 1290, 1820),
                         ("ridge", 2040, 2510), ("south", 2740, 3130)]:
    def column(key):
        i = headers.index(key)
        return np.array([float(r[i]) for r in rows[start:end]])
    frames = column("FrameTime")
    stats = {"frames": end-start, "fps": 1000/frames.mean(), "p99_ms": np.percentile(frames, 99),
             "max_ms": frames.max(), "pct_above_16_67ms": 100*np.mean(frames > 1000/60)}
    for key in ("GameThreadTime", "RenderThreadTime", "GPUTime"):
        stats[key] = column(key).mean()
    for key in ("GPUMem/LocalUsedMB", "PhysicalUsedMB"):
        stats[key] = column(key).max()
    summary[view] = {k: round(float(v), 2) for k, v in stats.items()}
report = json.dumps(summary, indent=2)
(out/"performance.json").write_text(report+"\n")
print(report)
