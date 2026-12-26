"""Add the tested Quectel RIL pair to the release on the owner's computer."""
import argparse
import hashlib
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

DRIVERS = {
    "libril.so": "7e7d8961f83f932caf9d1430148b8bc584f36a07726cc138de3540fdca490694",
    "libreference-ril.so": "f91b17c5ffc7d67ec8d104835764ac19475f846eed389826cb5f26fb287fd1ff",
}

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("base", type=Path)
    parser.add_argument("drivers", type=Path)
    args = parser.parse_args()
    files = {}
    for name, digest in DRIVERS.items():
        data = (args.drivers / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            parser.error(f"{name}: expected SHA-256 {digest}")
        files[name] = data
    output = args.base.with_name(args.base.name.replace("-base.zip", ".zip"))
    if output == args.base:
        parser.error("Expected a -base.zip archive")
    with ZipFile(args.base) as base:
        if base.testzip() or set(base.namelist()) & files.keys():
            parser.error("Invalid base archive")
        with ZipFile(output, "x", ZIP_DEFLATED) as module:
            for item in base.infolist():
                module.writestr(item, base.read(item))
            for name, data in files.items():
                module.writestr(name, data)
    print(output)

if __name__ == "__main__":
    main()
