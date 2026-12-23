"""Package a tested Windows ZIP using Microsoft's makemsix or MakeAppx.exe."""
import argparse
import filecmp
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import zipfile
from xml.sax.saxutils import escape, quoteattr

ROOT = Path(__file__).resolve().parents[1]
REQUIRED = ("Creator.exe", "ffmpeg.exe", "qt.conf", "plugins/platforms/qwindows.dll",
            "lib/mlt/libmltcore.dll", "lib/mlt/libmltavformat.dll", "licenses/THIRD-PARTY.txt",
            "licenses/Creator-LICENSE.txt")


def manifest(preview):
    if preview:
        name, publisher = "Creator.LocalPreview", "CN=Creator Local Preview"
        developer, title = "Creator Local Preview", "Creator Preview"
    else:
        fields = ("MSIX_NAME", "MSIX_PUBLISHER", "MSIX_PUBLISHER_DISPLAY_NAME", "MSIX_DISPLAY_NAME")
        missing = [key for key in fields if not os.getenv(key, "").strip()]
        if missing:
            raise SystemExit("Missing Partner Center settings: " + ", ".join(missing))
        name, publisher, developer, title = (os.environ[key].strip() for key in fields)
        if name == "Creator.LocalPreview" or not publisher.startswith("CN="):
            raise SystemExit("Use the exact Product identity from Partner Center.")
    version = os.getenv("MSIX_VERSION", "1.0.0.0")
    if not re.fullmatch(r"[1-9][0-9]{0,4}(?:\.[0-9]{1,5}){2}\.0", version) or any(
            int(part) > 65535 for part in version.split(".")):
        raise SystemExit("Use a Store version like 1.0.0.0 with the final component set to 0.")
    return f'''<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10"
         xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10"
         xmlns:rescap="http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities"
         IgnorableNamespaces="uap rescap">
  <Identity Name={quoteattr(name)} Publisher={quoteattr(publisher)} Version="{version}" ProcessorArchitecture="x64"/>
  <Properties>
    <DisplayName>{escape(title)}</DisplayName>
    <PublisherDisplayName>{escape(developer)}</PublisherDisplayName>
    <Logo>Assets\\StoreLogo.png</Logo>
  </Properties>
  <Dependencies>
    <TargetDeviceFamily Name="Windows.Desktop" MinVersion="10.0.19041.0" MaxVersionTested="10.0.26100.0"/>
  </Dependencies>
  <Resources><Resource Language="en-US"/></Resources>
  <Applications>
    <Application Id="Creator" Executable="Creator\\Creator.exe" EntryPoint="Windows.FullTrustApplication">
      <uap:VisualElements DisplayName={quoteattr(title)} Description="Edit video and audio and export MP4 files."
          BackgroundColor="transparent" Square44x44Logo="Assets\\Square44x44Logo.png"
          Square150x150Logo="Assets\\Square150x150Logo.png"/>
    </Application>
  </Applications>
  <Capabilities><rescap:Capability Name="runFullTrust"/></Capabilities>
</Package>
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preview", action="store_true", help="Use a local identity for packaging checks only")
    parser.add_argument("--zip", type=Path, default=ROOT / "build-windows/Creator-windows-x64.zip")
    args = parser.parse_args()
    xml = manifest(args.preview)
    tool = os.getenv("MSIX_TOOL") or shutil.which("makemsix") or shutil.which("MakeAppx.exe")
    if not tool:
        raise SystemExit("Set MSIX_TOOL to the path of makemsix or MakeAppx.exe.")
    sdk = Path(tool).stem.lower() == "makeappx"
    filename = "Creator-preview-x64.msix" if args.preview else "Creator-store-x64.msix"
    dest = args.zip.resolve().with_name(filename)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        work = Path(tmp)
        stage, unpacked, package = work / "stage", work / "unpacked", work / filename
        with zipfile.ZipFile(args.zip) as archive:
            for entry in archive.namelist():
                if not entry.startswith("Creator/") or ".." in entry.split("/") or "\\" in entry:
                    raise SystemExit(f"Unexpected ZIP path: {entry}")
            archive.extractall(stage)
        for path in REQUIRED:
            if not (stage / "Creator" / path).is_file():
                raise SystemExit(f"Missing Windows payload file: {path}")
        (stage / "Assets").mkdir()
        for logo in (ROOT / "assets/msix").glob("*.png"):
            shutil.copyfile(logo, stage / "Assets" / logo.name)
        (stage / "AppxManifest.xml").write_text(xml, encoding="utf-8")
        if sdk:
            subprocess.run([tool, "pack", "/d", stage, "/p", package], check=True)
            subprocess.run([tool, "unpack", "/p", package, "/d", unpacked], check=True)
        else:
            subprocess.run([tool, "pack", "-d", stage, "-p", package], check=True)
            subprocess.run([tool, "unpack", "-ss", "-p", package, "-d", unpacked], check=True)
        files = [p for p in stage.rglob("*") if p.is_file()]
        for src in files:
            relative = src.relative_to(stage)
            if not filecmp.cmp(src, unpacked / relative, shallow=False):
                raise SystemExit(f"Package verification failed for {relative}")
        package.replace(dest)
        print(f"Verified {len(files)} files in {dest}")
        if args.preview:
            print("Local preview only. Do not submit this unsigned preview to the Store.")


if __name__ == "__main__":
    main()
