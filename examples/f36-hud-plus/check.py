"""Run the 6WB process addon's host tests. No installation, network or car required."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="cc", help="host C compiler")
    parser.add_argument("--clusterhud", type=Path, required=True, help="clusterhud-service 0.5.21 checkout")
    parser.add_argument("--hud-plus", type=Path, required=True, help="HUD-Plus v1.0.9 checkout")
    args = parser.parse_args()
    example = Path(__file__).resolve().parent
    chs = args.clusterhud.resolve()
    render = args.hud_plus.resolve() / "src"
    compiler = str(Path(args.cc).resolve()) if Path(args.cc).is_file() else args.cc
    includes = [example.parents[1] / "src", render, chs / "include"]
    includes += [chs / "src" / name for name in ("proto", "backend", "render", "profile")]
    flags = ["-std=gnu99", "-DCHS_HOST", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter"]
    with tempfile.TemporaryDirectory() as temp:
        (Path(temp) / "out").mkdir()
        for case in ("rev_host", "test_sampling", "test_resume", "test_live", "test_m1"):
            inputs = [example / (case + ".c"), render / "util.c"]
            if case == "test_m1":
                # In 0.5.21 the alignment test casts to unsigned long, 32 bits on Win64.
                # Compile this external translation unit separately on that host.
                c05 = chs / "src/render/c05.c"
                if os.name == "nt":
                    obj = Path(temp) / "c05.o"
                    subprocess.run([compiler, *flags, "-Wno-pointer-to-int-cast",
                                    *["-I" + str(p) for p in includes], "-c", c05, "-o", obj],
                                   cwd=temp, check=True)
                    c05 = obj
                inputs += [c05, chs / "src/profile/bmw_6wb.c"]
            test = Path(temp) / (case + ".exe")
            subprocess.run([compiler, *flags, *["-I" + str(p) for p in includes],
                            *inputs, "-o", test], cwd=temp, check=True)
            result = subprocess.run([test], cwd=temp, check=True, timeout=90, stdout=subprocess.PIPE, text=True)
            print("\n".join(line for line in result.stdout.splitlines() if line.startswith("PASS")))


if __name__ == "__main__":
    main()
