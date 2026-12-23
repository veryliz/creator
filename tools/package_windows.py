"""Stage the MSYS2 UCRT64 runtime and test the portable ZIP before publishing."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

import pefile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-windows"
# MSYS2 ships these packages without a license file. The texts are in the licenses folder.
LICENSE_TEXTS = {
    "ffmpeg": "ffmpeg-COPYING.GPLv3", "gmp": "ffmpeg-COPYING.LGPLv3", "gnutls": "ffmpeg-COPYING.LGPLv2.1",
    "icu": "icu-LICENSE", "lame": "lame-COPYING", "libass": "libass-COPYING",
    "libcaca": "ffmpeg-COPYING.LGPLv2.1", "libidn2": "ffmpeg-COPYING.LGPLv3",
    "libssh": "ffmpeg-COPYING.LGPLv2.1", "libtheora": "libtheora-COPYING", "libvorbis": "libvorbis-COPYING",
    "libvpx": "libvpx-LICENSE", "libx264": "x264-COPYING", "nettle": "ffmpeg-COPYING.LGPLv3",
    "openal": "ffmpeg-COPYING.GPLv2", "opencore-amr": "opencore-amr-LICENSE", "p11-kit": "p11-kit-COPYING",
    "rtmpdump": "ffmpeg-COPYING.LGPLv2.1", "x265": "x265-COPYING", "xvidcore": "ffmpeg-COPYING.GPLv2",
    "zimg": "zimg-COPYING",
}


def imports(binary):
    with pefile.PE(str(binary), fast_load=True) as pe:
        if pe.FILE_HEADER.Machine != pefile.MACHINE_TYPE["IMAGE_FILE_MACHINE_AMD64"]:
            raise ValueError(f"Expected an x64 binary: {binary}")
        directories = ["IMAGE_DIRECTORY_ENTRY_IMPORT", "IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT"]
        pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY[d] for d in directories])
        return {entry.dll.decode("ascii").lower()
                for table in ("DIRECTORY_ENTRY_IMPORT", "DIRECTORY_ENTRY_DELAY_IMPORT")
                for entry in getattr(pe, table, [])}


def bundle_dlls(app, sdk, system):
    available = {p.name.lower(): p for p in (sdk / "bin").glob("*.dll")}
    pending = [*app.glob("*.exe"), *app.rglob("*.dll")]
    included = {p.name.lower() for p in pending}
    while pending:
        binary = pending.pop()
        for name in sorted(imports(binary)):
            if name in included or name.startswith(("api-ms-", "ext-ms-")):
                continue
            source = available.get(name)
            if source is None:
                if (system / name).is_file():
                    continue
                raise FileNotFoundError(f"{binary.name} needs {name}, missing from {sdk / 'bin'}")
            shutil.copy2(source, app / source.name)
            pending.append(app / source.name)
            included.add(name)


def pacman_section(text, name):
    match = re.search(rf"^%{name}%\n(.*?)(?:\n\n|\Z)", text, re.M | re.S)
    return match[1].splitlines() if match else []


def notices(app, sdk):
    """Record every bundled MSYS2 package with its license files and source archive."""
    owners = {}
    for files in (sdk.parent / "var/lib/pacman/local").glob("*/files"):
        paths = pacman_section(files.read_text(encoding="utf-8"), "FILES")
        owners.update((p.lower(), (files.parent, paths)) for p in paths if p.lower().endswith((".dll", ".exe")))
    packages = {}
    for binary in [*app.rglob("*.dll"), app / "ffmpeg.exe"]:
        relative = binary.relative_to(app).as_posix().lower()
        relative = relative.replace("plugins/", "share/qt6/plugins/") if "/" in relative else "bin/" + relative
        folder, paths = owners[f"{sdk.name}/{relative}".lower()]
        packages[folder] = paths
    entries = []
    for folder, paths in sorted(packages.items()):
        desc = (folder / "desc").read_text(encoding="utf-8")
        name, base, version = (pacman_section(desc, key)[0] for key in ("NAME", "BASE", "VERSION"))
        short = name.removeprefix("mingw-w64-ucrt-x86_64-")
        texts = [p for p in paths if "/share/licenses/" in p and not p.endswith("/")]
        for path in texts:
            target = app / "licenses" / short / path.split("/share/licenses/")[1].partition("/")[2]
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(sdk.parent / path, target)
        text = short + "/" if texts else LICENSE_TEXTS.get(short)
        if text is None or not (app / "licenses" / text).exists():
            raise FileNotFoundError(f"{name} has no license file. Add its text to licenses and LICENSE_TEXTS.")
        license_ids = ", ".join(pacman_section(desc, "LICENSE")).replace("spdx:", "")
        entries.append(f"{short} {version} ({license_ids}; see {text})\n"
                       f"  https://repo.msys2.org/mingw/sources/{base}-{version}.src.tar.zst")
    (app / "licenses/THIRD-PARTY.txt").write_text(
        "Third-party software in this package\n\n" + "\n\n".join(entries) + "\n", encoding="utf-8")
    print("Recorded", len(entries), "third-party packages")


def stage(app, sdk):
    app.mkdir()
    shutil.copy2(BUILD / "Creator.exe", app)
    # SDL2 compatibility loads SDL3 dynamically. Neither it nor plugins can
    # be discovered reliably by scanning the executable's import table.
    for name in ("ffmpeg.exe", "SDL3.dll"):
        shutil.copy2(sdk / "bin" / name, app)
    qt = sdk / "share/qt6/plugins"
    (app / "qt.conf").write_text("[Paths]\nPrefix=.\nPlugins=plugins\n", encoding="ascii")
    for plugin in ("platforms/qwindows.dll", "platforms/qoffscreen.dll",
                   "imageformats/qjpeg.dll", "imageformats/qgif.dll", "imageformats/qico.dll"):
        target = app / "plugins" / plugin
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(qt / plugin, target)
    (app / "lib/mlt").mkdir(parents=True)
    for module in ("libmltcore.dll", "libmltavformat.dll"):
        shutil.copy2(sdk / "lib/mlt" / module, app / "lib/mlt")
    shutil.copytree(sdk / "share/mlt", app / "share/mlt")
    shutil.copytree(ROOT / "licenses", app / "licenses")
    shutil.copy2(ROOT / "LICENSE", app / "licenses/Creator-LICENSE.txt")
    bundle_dlls(app, sdk, Path(os.environ["SystemRoot"]) / "System32")
    notices(app, sdk)


def verify(archive, directory):
    with zipfile.ZipFile(archive) as z:
        z.extractall(directory)
    app = directory / "Creator"
    windows = Path(os.environ["SystemRoot"])
    env = {k: v for k, v in os.environ.items()
           if not k.upper().startswith(("QT_", "MLT_", "SDL_", "FFMPEG_"))}
    env.update(PATH=os.pathsep.join(map(str, [windows / "System32", windows])),
               QT_QPA_PLATFORM="offscreen", SDL_AUDIODRIVER="dummy", QT_FORCE_STDERR_LOGGING="1")
    fixture = ROOT / "tests/fixture/Alpine journal.cutfield"
    subprocess.run([app / "Creator.exe", "--self-test", "--fixture", "--project", fixture,
                    "--save-test"], cwd=directory, env=env, check=True, timeout=240,
                   # A windowed app has no output unless its handles are passed explicitly.
                   stdout=sys.stdout, stderr=sys.stdout)
    # Decode both streams from the 30-second export with the bundled encoder.
    subprocess.run([app / "ffmpeg.exe", "-v", "error", "-xerror", "-i", "native-test-output.mp4",
                    "-map", "0:v:0", "-map", "0:a:0", "-f", "null", "-"],
                   cwd=directory, env=env, check=True, timeout=60)


def main():
    if os.name != "nt" or len(sys.argv) != 2:
        sys.exit("Run make windows in the MSYS2 UCRT64 shell.")
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        work = Path(tmp)
        stage(work / "Creator", Path(sys.argv[1]))
        archive = Path(shutil.make_archive(str(work / "Creator-windows-x64"), "zip", work, "Creator"))
        verify(archive, work / "Extracted app")
        archive.replace(BUILD / archive.name)
        print("Ready:", BUILD / archive.name)


if __name__ == "__main__":
    main()
