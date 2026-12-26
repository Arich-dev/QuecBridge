"""Build from the Pixel ABI libraries and Quectel AIDL3 pair in out/."""
import os
from pathlib import Path
import shutil
import subprocess
import zipfile

root = Path(__file__).resolve().parent
os.chdir(root)
zig = os.environ.get("ZIG") or shutil.which("zig")
if not zig:
    zig = next((Path.home() / "Downloads").glob("zig-x86_64-windows-*/zig.exe"))


def run(*args):
    subprocess.run(args, check=True)


target = ["-target", "aarch64-linux-musl"]
Path("out").mkdir(exist_ok=True)
run(zig, "cc", *target, "-static", "-Os", "-s", "quec-pty.c", "-o", "out/quec-pty")
for source, name, libs in [
    ("trial", "radio", []),
    ("voice", "voice", ["out/libaaudio.so", "out/libtinyalsa.so"]),
]:
    obj = f"out/{name}.o"
    run(zig, "cc", *target, "-nostdlib", "-fPIC", "-fno-stack-protector",
        "-fno-sanitize=all", "-c", source + ".c", "-o", obj)
    run(zig, "ld.lld", "-pie", "--dynamic-linker", "/system/bin/linker64",
        "-export-dynamic", obj, "out/libc.so", "out/libdl.so", *libs, "-o", f"out/{name}")

run("javac", "--release", "11", "-d", "out", "module/Route.java")
run("java", "-cp", "analysis-tools/r8.jar", "com.android.tools.r8.D8",
    "--min-api", "30", "--output", "out/route.jar", "out/Route.class")
archive = Path("QuecBridge-0.1.2-base.zip")
with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as package:
    for file in [Path("module/module.prop"), *sorted(Path("module").glob("*.sh"))]:
        package.writestr(file.name, file.read_text(encoding="utf-8").rstrip() + "\n")
    for name in ("radio", "voice", "quec-pty", "route.jar"):
        package.write(Path("out") / name, name)
with zipfile.ZipFile(archive) as package:
    assert package.testzip() is None
    print(archive, package.namelist())
