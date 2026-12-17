"""Start independent Godot processes and compare the host and client results."""

import subprocess
import sys
import time
from pathlib import Path


def main():
    root = Path(__file__).resolve().parents[1]
    out = root / ".build"
    out.mkdir(exist_ok=True)
    command = [
        sys.argv[1], "--headless", "--path", str(root / "game"),
        "--script", "../tests/lan_test.gd", "--max-fps", "90",
    ]
    full = "--full" in sys.argv
    processes = []
    results = []
    started = time.monotonic()
    try:
        for i in range(8 if full else 2):
            role = "host" if not i else (f"client{i}" if full else "client")
            log = out / f"{role}.log"
            extra = ["--host" if not i else "--client"]
            launch = command
            if i == 1 and "--render" in sys.argv:
                launch = [command[0], "--audio-driver", "Dummy", *command[2:]]
            if full:
                extra.append("--full")
            with log.open("w") as output:
                process = subprocess.Popen(
                    [*launch, "--log-file", str(out / f"{role}-engine.log"), "--", *extra],
                    stdout=output, stderr=subprocess.STDOUT,
                )
            processes.append((role, process, log))
            if role == "host":
                while "LISTENING" not in log.read_text(errors="replace"):
                    if process.poll() is not None or time.monotonic() - started > 15:
                        raise RuntimeError("Host did not open the lobby")
                    time.sleep(0.1)
        for role, process, log in processes:
            code = process.wait(timeout=max(1, (40 if full else 105) - (time.monotonic() - started)))
            text = log.read_text(errors="replace")
            marker = "FULL GRID PASSED" if full else f"LAN {role.upper()} PASSED"
            if code or "ERROR:" in text or marker not in text:
                raise RuntimeError(f"{role} failed")
            tag = "SEAT " if full else "RESULT "
            results.append(next(line for line in text.splitlines() if line.startswith(tag)))
        if full and set(results) != {f"SEAT {i}" for i in range(8)}:
            raise RuntimeError("Duplicate or missing driving seat")
        if not full and results[0] != results[1]:
            raise RuntimeError("Host and client disagree about the finish")
    finally:
        for role, process, log in processes:
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=5)
            print(role, log.read_text(errors="replace")[-2500:])


if __name__ == "__main__":
    main()
