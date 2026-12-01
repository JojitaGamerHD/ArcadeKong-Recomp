import argparse
from pathlib import Path
import shutil
import zipfile


def main():
    parser = argparse.ArgumentParser()
    for name in ("resources", "output", "dex", "runtime", "sdl"):
        parser.add_argument(name, type=Path)
    parser.add_argument("abi", choices=("arm64-v8a", "x86_64"))
    options = parser.parse_args()
    additions = {
        "classes.dex": options.dex,
        f"lib/{options.abi}/libarcade.so": options.runtime,
        f"lib/{options.abi}/libSDL2.so": options.sdl,
    }
    shutil.copyfile(options.resources, options.output)
    with zipfile.ZipFile(options.output, "a", compression=zipfile.ZIP_DEFLATED) as apk:
        names = set(apk.namelist())
        if names.intersection(additions):
            raise ValueError("APK resources already contain code or native libraries")
        if any(name.lower().endswith((".nes", ".fds", ".m4a")) for name in names):
            raise ValueError("Private media in the Android asset staging directory")
        for name, source in additions.items():
            apk.write(source, name)


if __name__ == "__main__":
    main()
