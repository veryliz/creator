.DEFAULT_GOAL := build
.PHONY: configure build test run package clean

JOBS ?= 5
CONFIG ?= Release

.PHONY: windows
ifeq ($(MSYSTEM),UCRT64)
configure:
	cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=$(CONFIG) -DCMAKE_PREFIX_PATH="$$(cygpath -m /ucrt64)"

build: configure
	cmake --build build-windows --parallel $(JOBS)

test: build
	MLT_REPOSITORY="$$(cygpath -m /ucrt64/lib/mlt)" MLT_DATA="$$(cygpath -m /ucrt64/share/mlt)" ctest --test-dir build-windows --output-on-failure

run: build
	MLT_REPOSITORY="$$(cygpath -m /ucrt64/lib/mlt)" MLT_DATA="$$(cygpath -m /ucrt64/share/mlt)" ./build-windows/Creator.exe

windows package: build
	/ucrt64/bin/python.exe tools/package_windows.py "$$(cygpath -m /ucrt64)"

clean:
	cmake --build build-windows --target clean
else
windows:
	@echo "Use the MSYS2 UCRT64 shell on Windows or the Windows build workflow. See README.md."
	@exit 1

SDK := $(CURDIR)/.sdk
QTROOT ?= $(SDK)/qt
MLTROOT ?= $(SDK)/mlt
FFMPEG_BIN ?= /opt/homebrew/opt/ffmpeg/bin/ffmpeg
export PATH := $(SDK)/cmake/bin:$(SDK)/bin:$(PATH)
export CMAKE_PREFIX_PATH := $(QTROOT):$(MLTROOT):/opt/homebrew/opt/sdl2:/opt/homebrew/opt/openssl@3:$(CMAKE_PREFIX_PATH)
ifneq ($(wildcard $(MLTROOT)/lib/mlt),)
export MLT_REPOSITORY := $(MLTROOT)/lib/mlt
export MLT_DATA := $(MLTROOT)/share/mlt
endif

configure:
	@test -f "$(FFMPEG_BIN)" && test -x "$(FFMPEG_BIN)" || { echo "Set FFMPEG_BIN to an executable FFmpeg with libx264 and AAC"; exit 1; }
	env cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=$(CONFIG) -DFFMPEG_BIN:FILEPATH="$(FFMPEG_BIN)"

build: configure
	env cmake --build build --parallel $(JOBS)

test: build
	env ctest --test-dir build --output-on-failure

run: build
	./build/Creator.app/Contents/MacOS/Creator

package: build
	@mkdir -p build/dist
	@stage=$$(mktemp -d "$(CURDIR)/build/dist/.stage.XXXXXX") && \
	python3 tools/package_mac.py --app build/Creator.app --qt "$(QTROOT)" --mlt "$(MLTROOT)" --ffmpeg "$(FFMPEG_BIN)" --stage "$$stage" --identity "$(or $(CODESIGN_IDENTITY),-)" && \
	env -u MLT_REPOSITORY -u MLT_DATA PATH=/usr/bin:/bin:/usr/sbin:/sbin QT_QPA_PLATFORM=offscreen SDL_AUDIODRIVER=dummy "$$stage/Creator.app/Contents/MacOS/Creator" --self-test --fixture --project "tests/fixture/Alpine journal.cutfield" && \
	{ test -z "$(NOTARY_KEY)" || bash tools/notarize_mac.sh "$$stage/Creator.app"; } && \
	ditto -c -k --keepParent --norsrc --noextattr "$$stage/Creator.app" "$$stage/Creator-mac-arm64.zip" && \
	( if test -d build/dist/Creator.app; then mv build/dist/Creator.app "$$stage/previous.app"; fi ) && \
	mv "$$stage/Creator.app" build/dist/Creator.app && \
	mv "$$stage/Creator-mac-arm64.zip" build/Creator-mac-arm64.zip && \
	echo "Ready: build/dist/Creator.app and build/Creator-mac-arm64.zip"

clean:
	@if test -f build/build.ninja; then cmake --build build --target clean; fi
endif

# Wrap an already tested Windows artifact, including when running on macOS.
WINDOWS_ZIP ?= build-windows/Creator-windows-x64.zip
MSIX_PYTHON ?= $(if $(filter UCRT64,$(MSYSTEM)),/ucrt64/bin/python.exe,python3)
.PHONY: msix msix-preview
msix msix-preview:
	$(MSIX_PYTHON) tools/package_msix.py --zip "$(WINDOWS_ZIP)" $(if $(filter msix-preview,$@),--preview)
