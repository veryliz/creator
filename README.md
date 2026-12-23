# Creator

## Remove the export limit

Exports of up to 30 seconds are free. Register once to export longer videos:

1. Open [platform.status402.io](https://platform.status402.io) and sign up with your email or Gmail account.
2. Add $5 of credit to your account. You get another $5 free.
3. Add the Dreamer MCP server to your favorite AI, such as ChatGPT, Claude, Gemini, Cursor or Grok. The [Dreamer page](https://platform.status402.io/account/catalog?q=drea&tool=gozcu/group/dream-v2) has the details. The server address is:

   ```text
   https://platform.status402.io/mcp/paid/veryliz/scope/dev/gozcu/group/dream-v2
   ```

4. Ask your AI: **"Hey Dreamer, register me"**. Registration uses $5 of your credit, and your license arrives by email right away.
5. Save the `.cutkey` file from the email. In Creator, choose **☰ → Registration**, select the file, enter the same email address and choose **Register**. Do this within five days, before the license file expires.

### Create videos with Dreamer

Use your remaining credit to create photos and videos with HappyWan. Ask **"Dreamer, create a video"**, or ask Dreamer what it can do. You can upload photos or create images, then turn them into a video and edit it in Creator.

## Install Creator

Download the ZIP for your system from the [latest release](https://github.com/veryliz/creator/releases/latest).

**Mac** (Apple silicon, macOS 26 or newer): open the ZIP and move **Creator.app** to Applications. Version 0.1.3 is not notarized by Apple, so macOS blocks it the first time. To open it:

1. Double-click **Creator.app** and dismiss the warning.
2. Open **System Settings → Privacy & Security** and scroll down to **Security**.
3. Next to the message about Creator, choose **Open Anyway** and confirm.

**Windows** (x64, experimental): extract the whole ZIP and run **Creator.exe** from the extracted folder. The app is not signed. If SmartScreen appears, choose **More info → Run anyway**.

## About Creator

A C++20 video editor for Apple silicon with an experimental Windows x64 build. The app includes Qt 6, MLT 7, SDL2, OpenSSL and FFmpeg. It runs locally without a Python environment. The existing Python editor and Certificate Creator can stay installed.

![Five-layer edit in Creator](tests/preview.png)

## First-time Mac setup

The build dependencies are not stored in Git, so set them up once after cloning. You need an Apple silicon Mac, [Homebrew](https://brew.sh) in `/opt/homebrew` and the macOS command line tools (`xcode-select --install`). Then run the following from the project root.

```sh
bash tools/mac-deps.sh
make
```

The script installs any missing Homebrew packages (FFmpeg, OpenSSL 3, SDL2 and pkgconf) without upgrading the ones you have. It then fills the ignored `.sdk` directory, which takes about 350 MB:

| Location | Contents | Source |
| --- | --- | --- |
| `.sdk/qt` | Qt 6.10.3 (qtbase) | Qt download servers, through aqtinstall |
| `.sdk/mlt` | MLT 7.42.0, core and avformat modules | Compiled from the official source release |
| `.sdk/cmake`, `.sdk/bin/ninja` | CMake 4.5.1 and Ninja 1.13.2 | PyPI |

Running the script again keeps components that are already there. To reinstall one, delete its folder or file first. MLT is linked to the Homebrew FFmpeg libraries, and the app includes the Homebrew `ffmpeg` program, so if a Homebrew upgrade moves FFmpeg to a new major version, delete `.sdk/mlt` and run the script again.

## Mac Make targets

Run these commands from the project root after the first-time setup.

| Command | Result |
| --- | --- |
| `make` or `make build` | Compile the development app in `build/Creator.app` |
| `make run` | Build and launch the development app |
| `make test` | Run both CTest suites |
| `make package` | Build, sign and test the standalone `build/dist/Creator.app` and create `build/Creator-mac-arm64.zip` |
| `make clean` | Clean compiled objects while preserving the SDK and packaged app |

Both Mac builds include FFmpeg next to the Creator executable. Running `make` restores the encoder in an existing development build. Use the standalone app to run without the development SDK. Override QTROOT, MLTROOT and FFMPEG_BIN when using an external SDK.

## Try a first edit

1. Open **Creator.app**. For a clean copy, extract **Creator-mac-arm64.zip** in a local folder outside cloud sync. This development build has an ad hoc signature and has not been notarized.
2. Open **☰ → Open project** and choose [Alpine journal.cutfield](tests/fixture/Alpine%20journal.cutfield). The five tracks contain two adjoining movies, a video overlay, a transparent logo, a timed blur and a soundtrack. Use **Save as** to keep the example intact.
3. Press **Space** to play. At two seconds the balloon overlay appears. The blur disappears at four seconds and returns at five. Click a track, then use **←** or **→** to step through individual frames.
4. For a ten-second clip, enter **0** in **First** and **299** in **Last**. Both ends count. Check **Output → Export selected frames only** and choose **Export MP4**. This exports the visible composition and audible mix across all layers.
5. Save an editable project from the menu. A project holds references to its media. Keep those files accessible, ideally in the same folder tree as the project.

## Editing controls

| To do this | Use this control |
| --- | --- |
| Import movies, stills or sound | **Append → Import**, click the empty preview, or drop files on the window. Each file gets a new track. Pictures follow the last picture. Audio begins at the playhead. |
| Create an empty track | **Append → Blank Video Layer** or **Blank Audio Layer**. New projects start with no tracks. |
| Zoom the preview | Scroll or pinch over the preview, or use **−** and **+** next to the timecode. The percentage is relative to Fit (25–800%). Click the percentage to fit the video again. Keyboard shortcuts are **Ctrl +**, **Ctrl −** and **Ctrl 0** (use **⌘** on Mac). |
| Pan the preview | Drag the zoomed image. While cropping, moving an overlay or drawing a blur, hold **Option** or **Alt** and drag, or drag with the middle mouse button. Preview zoom and pan leave export framing unchanged. |
| Select frames | Click a frame or drag across a range. Double-click a clip to select it from start to end. After a split, only the clicked piece is selected. Shift with an arrow extends the range. Drag on the ruler to scrub. Escape clears a selection. |
| Cut or hold a frame | **S** splits at the playhead. **D** clears selected frames and leaves a gap. **Duplicate** on a single frame adds a silent hold. **Keep only** shifts the retained segment to frame zero. |
| Speed up one piece | Split at each end with **S** if needed. Right-click the piece and choose **Clip speed**, or click it and use **Layer → Speed**. Pick a preset or enter a custom percentage from **100% to 800%**. Choose **1× Normal** to restore the original speed. |
| Edit several layers | Select a range, then change **This track** to **All unlocked**. Delete, Duplicate and Keep only follow that choice. A new drag returns to one track. |
| Move a clip and everything after it | Press **M** to toggle **Move clip**, or hold **Option** or **Alt** while dragging. Drag a piece along its track to move it and every later piece by the same amount, preserving gaps. Dragging left stops at the previous piece. **Move clip to frame** and changing **Timeline start** in **Clip timing** also move later clips. |
| Move just one clip | In **Move clip** mode, hold **Shift** while dragging to move one clip or swap it past the midpoint of a touching neighbor. Dragging to another compatible track or choosing **Move to track** transfers only the selected piece. |
| Separate the soundtrack | Right-click a clip or track and choose the detach command. Edit the new audio track independently. The original media stays intact. |
| Position an overlay | **Overlay** adds a movie at the playhead or a still over the selected range. Movies start muted. Adjust the audio level to restore sound. In **Layer → Move or resize area**, drag inside, drag a corner or Shift-drag a new box. |
| Make blur intermittent | Highlight a range and choose **Blur area**. Draw the rectangle. On that blur layer, select another interval and choose **Show in range** or **Hide in range**. Without a selection a new blur runs from the playhead to the end. |
| Frame the output | Draw a **Crop** box or use **Output** for presets and even dimensions. Choose **Fit** for padding or **Fill** for trimmed edges. Clear **Use crop size for output** to keep the chosen pixel dimensions. |
| Protect a layer | Click its padlock. The colored dot controls visibility and sound. Both settings persist in the project. |
| Navigate a cut | **B** adds a named track bookmark. Click a flag or open **Bookmarks**. The lower toolbar provides timeline zoom, Undo and Redo. |

Speed changes apply to preview and export. For example, a six-second clip at **2×** lasts three seconds. Later clips on that track move three seconds earlier, keeping any gaps. Attached audio plays faster and rises in pitch. Other tracks, including detached audio, stay in place.

## Registration

Exports of up to 30 seconds (900 frames at 30 fps) are free, including a selected range inside a longer project. Longer exports use the existing certificate system. The editor reads prior status402.io and Cutfield registrations without rewriting them. New activations are stored in the native app's own local data directory.

To register, follow the steps in [Remove the export limit](#remove-the-export-limit). The five-day window applies to first use. Once activated, the local registration continues to work after the certificate expires. Deleting that record or moving computers may require a new certificate. The source contains the public issuer certificate only.

## Build and test

CMake 3.22 or newer, C++20, Qt 6.5 or newer with Widgets and Concurrent, MLT 7 with MLT++ and the core and avformat modules, SDL2 and OpenSSL 3 are required. On macOS, CMake finds the Homebrew FFmpeg or one on PATH and copies it into the app. To select another executable with libx264 and AAC, configure with `-DFFMPEG_BIN=/absolute/path/to/ffmpeg`. Set CMAKE_PREFIX_PATH to your SDK prefixes. The Mac package uses Qt 6.10.3, MLT 7.42.0 and SDL 2.32.10.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 5
ctest --test-dir build --output-on-failure
```

The CTest suites cover model operations, offscreen UI gestures, playback with a dummy audio device, project compatibility, rendering and export policy. The integration suite uses the media in tests/fixture. It tests the free or registered branch according to the profile running it.

### Package on an Apple silicon Mac

Complete the [first-time Mac setup](#first-time-mac-setup). To use external SDKs instead, set QTROOT to the Qt macos SDK directory, MLTROOT to the MLT installation prefix and FFMPEG_BIN to an arm64 FFmpeg executable. Notices are collected only for Homebrew libraries, so add those of any other build yourself. The packaging helper expects the Homebrew SDL2 and OpenSSL 3 prefixes, Ninja, Python 3 and the macOS command line tools.

```sh
make package
```

The helper assembles and signs a standalone app in build/dist, verifies its nested binaries, runs an integration pass and writes the ZIP into the build directory. macOS file providers can add Finder metadata to unpacked apps. For strict signature verification, extract the ZIP in a local unsynced folder.

New Homebrew installations provide SDL2 through sdl2-compat, which loads SDL3 at run time. The helper detects this and includes SDL3 in the app.

To build on GitHub instead, select **Actions → Build Creator for Mac → Run workflow** and download **Creator-mac-arm64.zip** from the successful run. The workflow is `.github/workflows/mac.yml`. The app has an ad hoc signature unless you [set up signing](#sign-and-notarize-the-mac-app).

### Sign and notarize the Mac app

With an [Apple Developer Program](https://developer.apple.com/programs/) membership, the Mac workflow can sign and notarize the app so that it opens without **Open Anyway**. Add these repository secrets under **Settings → Secrets and variables → Actions**:

| Secret | Value |
| --- | --- |
| `MACOS_CERTIFICATE` | A **Developer ID Application** certificate with its private key, exported as a `.p12` file and encoded with `base64` |
| `MACOS_CERTIFICATE_PASSWORD` | The password of the `.p12` file |
| `NOTARY_API_KEY` | The contents of the `.p8` file of an App Store Connect team API key with Developer access |
| `NOTARY_KEY_ID` | The ID of that key |
| `NOTARY_ISSUER` | The issuer ID shown above the list of keys |

Without `MACOS_CERTIFICATE`, the workflow builds an app with an ad hoc signature. To sign locally, set CODESIGN_IDENTITY to the certificate name when you run `make package`. To notarize as well, set NOTARY_KEY to the path of the `.p8` file, NOTARY_KEY_ID and NOTARY_ISSUER.

### Build a portable Windows x64 ZIP

From a Mac, you can use the included manual GitHub Actions workflow. Put the project in a private GitHub repository with `.github/workflows/win.yml` on its default branch. Select **Actions → Build Creator for Windows → Run workflow**. Download **Creator-windows-x64.zip** from the successful run. The job runs on Windows and uploads the ZIP as a workflow artifact. It does not publish a release.

To build locally on a Windows x64 machine, install [MSYS2](https://www.msys2.org/) and open **MSYS2 UCRT64**. Run `pacman -Syu`. If asked to close the shell, reopen UCRT64 and repeat the update. For a project extracted to `C:\Projects\creator`, run the following in UCRT64.

```sh
cd /c/Projects/creator
bash tools/windows-deps.sh
make windows
```

The helper installs the build dependencies into MSYS2. For subsequent builds, run `make windows` again. Use `make windows JOBS=2` on a low-memory machine. In UCRT64, `make build`, `make test`, `make run` and `make package` also target Windows.

The packager collects Qt plugins, MLT modules and data, SDL, FFmpeg, OpenSSL and transitive DLLs. It extracts the ZIP into a fresh directory and runs the editor integration tests with offscreen Qt, dummy audio and a Windows-only search path. It checks the resulting MP4 by decoding both streams with the bundled FFmpeg. Only a passing build replaces `build-windows/Creator-windows-x64.zip`.

Distribute the whole ZIP. Users extract the entire Creator folder and launch **Creator.exe**. The portable build is unsigned. Before public release, test it on a clean Windows machine with real audio and review the dependency licenses.

### Build a Microsoft Store MSIX

Start with the tested Windows x64 ZIP from the Windows workflow or `make windows`. Set `WINDOWS_ZIP` if the ZIP is outside `build-windows/`. Set `MSIX_TOOL` to the Windows SDK's `MakeAppx.exe` or Microsoft's [makemsix](https://github.com/microsoft/msix-packaging) built with packing support.

Run `make msix-preview` to verify packaging with a local test identity. This unsigned preview is for inspection only.

For `make msix`, export these environment variables from [Partner Center's Product identity page](https://learn.microsoft.com/en-us/windows/apps/publish/view-app-identity-details).

| Environment variable | Value |
| --- | --- |
| MSIX_NAME | Package/Identity/Name |
| MSIX_PUBLISHER | Package/Identity/Publisher, including CN= |
| MSIX_PUBLISHER_DISPLAY_NAME | Package/Properties/PublisherDisplayName |
| MSIX_DISPLAY_NAME | Exact reserved app title |
| MSIX_VERSION | Four-part package version, initially 1.0.0.0. Increase it for updates and leave the fourth number at zero. |

Both targets pack and unpack the app and compare each input file before writing the MSIX next to the ZIP. Only `Creator-store-x64.msix` is intended for Partner Center. Packaging does not upload or publish anything. Verify the app on Windows before release.

## Implementation and limits

- Creator reads version 1 and 2 JSON projects at 30 fps. Projects with speed changes or fractional source cuts are saved as version 2 and require an updated Creator. Other projects stay at version 1. The timeline uses half-open ranges internally. Video and audio establish movie length. A blur cannot extend it.
- MLT playlists decode and seek each track. The C++ compositor draws the layers and rectangular blur, and mixes 48 kHz stereo PCM. The preview buffers up to four frames. The exporter sends the same composition to FFmpeg for H.264 video and AAC audio, checks frame count, dimensions and audio, then commits the output.
- The working canvas is 1920 × 1080 SDR. Larger output sizes upscale that canvas. A small preview and the final render can differ. Check time-critical edits on variable-rate footage and inspect blur coverage before sharing sensitive video.
- There is no autosave, automatic media relinking, proxy generation or motion tracking. Save often. Test on copies of important projects. Hardware audio output, long projects, Windows deployment and public release packaging still need validation.
- The packaging helpers collect the notices of the libraries they bundle. Review them and the distribution requirements before a public release.

## License

Copyright (C) 2026 Emrah Gozcu.

Creator is free software. You can redistribute it and modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License or, at your option, any later version. It comes without any warranty. See [LICENSE](LICENSE) for the full terms.

The packaged apps include third-party software under its own licenses, such as Qt, MLT, FFmpeg, x264 and x265. Each package has a licenses folder with their license texts and a `THIRD-PARTY.txt` file that lists the bundled versions and where to get their source. The license does not grant rights to the status402.io name or logo.
