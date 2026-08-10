from __future__ import annotations

import argparse
import subprocess


def run(*args: str) -> None:
    print("$", " ".join(args))
    subprocess.run(args, check=True)


parser = argparse.ArgumentParser(description="Thin Metroplex CMake helper")
parser.add_argument("--config", choices=("dev", "release"), default="dev")
parser.add_argument("--clean", action="store_true")
args = parser.parse_args()

if args.clean:
    run("cmake", "--build", "--preset", args.config, "--target", "clean")
run("cmake", "--preset", args.config)
run("cmake", "--build", "--preset", args.config)
