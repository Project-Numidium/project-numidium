"""Check moving and stationary sunlight with a fixed camera in Seyda Neen."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

from test_render_baseline import prepare, SCENES


def check(binary, data, profile, scale):
    profile.mkdir()
    prepare(binary, data, profile, "seyda", SCENES["seyda"], "vulkan")
    (profile / "data/sun.nscripts").write_text("SERVER: sun.v2.lua\n", encoding="utf-8")
    (profile / "data/sun.v2.lua").write_text(
        f"Numidium.Services.TimeService:SetTimeScale({scale})\n", encoding="utf-8")
    with (profile / "numidium.cfg").open("a", encoding="utf-8") as cfg:
        cfg.write("content=sun.nscripts\n")
    with (profile / "settings.cfg").open("a", encoding="utf-8") as settings:
        settings.write("[Shadows]\nenable shadows = true\nobject shadows = true\nterrain shadows = true\n"
                       "shadow map resolution = 1024\nnumber of shadow maps = 3\nmaximum shadow map distance = 8195\n")

    env = dict(os.environ, NUMIDIUM_DEBUG_LEVEL="VERBOSE", NUMIDIUM_VSG_PROFILE="1")
    env.pop("NUMIDIUM_VSG_UNCACHED_SHADOWS", None)
    log = profile / "client.log"
    with log.open("wb") as output:
        subprocess.run([binary, "--replace=config", "--config", profile], cwd=profile, env=env,
                       stdout=output, stderr=subprocess.STDOUT, check=True, timeout=150)
    text = log.read_text(encoding="utf-8", errors="replace")
    steady, end, _ = text.partition("BASELINE_SAMPLE_BEGIN")[2].partition("BASELINE_SAMPLE_END")
    if not end or " E] " in text or "Quitting peacefully" not in text:
        raise SystemExit(f"Sunlight run failed in {log}")
    blocks = re.findall(r"VSG cached cascades: (\d+) of 360, nearest: (\d+) of 120", steady)
    # Discard the first report, which includes frames before the sample window.
    if len(blocks) < 2:
        raise SystemExit(f"Missing steady shadow samples in {log}")
    for total, near in blocks[1:]:
        if scale and (int(near) or int(total) >= 240):
            raise SystemExit(f"Moving shadows stayed cached in {log}")
        if not scale and (total, near) != ("360", "120"):
            raise SystemExit(f"Stationary shadows were rerendered in {log}")
    print(profile.name, "total and nearest cache hits", blocks[1:], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    args = parser.parse_args()
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="vsg-sun-", dir=scratch))
    for name, scale in (("moving", 30), ("stationary", 0)):
        check(args.numidium.resolve(), args.data.resolve(), folder / name, scale)
