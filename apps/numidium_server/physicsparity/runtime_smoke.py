"""Exercise real opt-in desktop/private and dedicated loopback sessions in fresh profiles."""

import argparse
import os
from pathlib import Path
import re
import signal
import socket
import subprocess
import sys
import tempfile
import time

import baseline

sys.path.insert(0, str(baseline.ROOT / "scripts"))
from test_inventory_ui import run_game


def verify(name, output):
    if name != "dedicated":
        (directory / f"{name}.log").write_text(output, encoding="utf-8")
    if args.bullet:
        if "world queries bodies=" in output or "Experimental Jolt" in output:
            raise RuntimeError(f"{name}: control unexpectedly enabled Jolt")
        print(name, "Bullet control")
        return
    owner = "client" if name == "network" else "server"
    hits = re.findall(rf"Jolt {owner} world queries bodies=([1-9][0-9]*) cylinder=1 hit=1", output)
    if not hits:
        raise RuntimeError(f"{name}: missing {owner} Jolt cylinder hit")
    print(name, owner, "Jolt cylinder hits in scenes with body counts", hits)


def loopback(client, server, data):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
    config = directory / "server.cfg"
    config.write_text(f'data="{data.as_posix()}"\ncontent=Morrowind.esm\nfallback-archive=Morrowind.bsa\n'
                      'cell=Balmora, Guild of Mages\n', encoding="utf-8")
    log = directory / "dedicated.log"
    profile = directory / "network"
    profile.mkdir()
    with log.open("w", encoding="utf-8") as stream:
        process = subprocess.Popen(
            [server, "--config", config, "--bind", "127.0.0.1", "--port", str(port),
             "--user-data", directory / "server"], cwd=directory, stdout=stream, stderr=subprocess.STDOUT,
            creationflags=subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0)
        try:
            deadline = time.monotonic() + 60
            while f"Listening on 127.0.0.1 UDP port {port}" not in log.read_text(errors="replace"):
                if process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError(f"Server failed to listen, see {log}")
                time.sleep(0.1)
            run_game(client, data, profile, "network", join_port=port, check_run=verify)
            if process.poll() is not None:
                raise RuntimeError("Server exited during test")
        finally:
            if process.poll() is None:
                try:
                    process.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGINT)
                    process.wait(timeout=20)
                finally:
                    if process.poll() is None:
                        process.kill()
                        process.wait()
    if process.returncode:
        raise RuntimeError(f"Server exit {process.returncode}")
    verify("dedicated", log.read_text(errors="replace"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--build", type=Path, default=baseline.BUILD)
    parser.add_argument("--isolated", action="store_true", help="Check the Jolt-only build using standard executable names")
    parser.add_argument("--server", type=Path, help="Dedicated server executable from a separate build")
    parser.add_argument("--only", choices=("private", "loopback"))
    parser.add_argument("--bullet", action="store_true", help="Run the same scenarios on the normal binaries")
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="jolt-runtime-", dir=baseline.SCRATCH))
    print("Artifacts in", directory, flush=True)
    suffix = ".exe" if os.name == "nt" else ""
    if args.bullet and args.isolated:
        parser.error("Select a single runtime")
    standard = args.bullet or args.isolated
    binary = (args.build / (("numidium" if standard else "numidium-jolt-client") + suffix)).resolve()
    server = (args.build / (("numidium-server" if standard else "numidium-jolt-server") + suffix)).resolve()
    if args.server:
        if args.bullet:
            parser.error("--server requires the Jolt client and verification checks")
        server = args.server.resolve(strict=True)
    args.data = args.data.resolve()
    os.chdir(directory)
    if args.only != "loopback":
        private = directory / "private"
        private.mkdir()
        run_game(binary, args.data.resolve(), private, "singleplayer", check_run=verify)
    if args.only != "private":
        loopback(binary, server, args.data)
