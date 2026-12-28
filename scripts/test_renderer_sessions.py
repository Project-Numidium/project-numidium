'''Exercise saves and multiplayer with different renderers using disposable profiles.'''

import argparse
from pathlib import Path
import tempfile

import test_inventory_ui
import test_oblivion_sessions


def check_morrowind(binary, data, profile, first, second):
    def check_run(step, text):
        (profile / f"{step}.log").write_text(text, encoding="utf-8")
        backend = second if step == "resume" else first
        if ("VSG client UI ready" in text) != (backend == "vulkan"):
            raise SystemExit(f"Expected {backend} for {step} in {profile}")
        if backend == "vulkan" and "VSG client scene: live" not in text:
            raise SystemExit(f"Missing playable Vulkan scene in {profile}")

    # The map fixture checks exploration data in the actual SQLite snapshot on both launches.
    test_inventory_ui.run_game(binary, data, profile, "map", renderer=first, resume_renderer=second,
                               check_run=check_run)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--numidium", type=Path, required=True)
    parser.add_argument("--morrowind", type=Path)
    parser.add_argument("--oblivion", type=Path)
    parser.add_argument("--first", choices=("opengl", "vulkan"))
    args = parser.parse_args()
    if not (args.morrowind or args.oblivion):
        parser.error("Specify at least one game data directory")
    scratch = Path(__file__).resolve().parents[1] / "ai-tests"
    scratch.mkdir(exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="renderer-sessions-", dir=scratch))
    print(output, flush=True)
    for first, second in (("opengl", "vulkan"), ("vulkan", "opengl")):
        if args.first and args.first != first:
            continue
        for name, data, check in (("morrowind", args.morrowind, check_morrowind),
                                  ("oblivion", args.oblivion, test_oblivion_sessions.shared)):
            if data:
                profile = output / f"{name}-{first}-{second}"
                profile.mkdir()
                print(profile.name, flush=True)
                check(args.numidium.resolve(), data.resolve(), profile, first, second)
