# Building GHOVLZ! DAW

This is a CMake project. CMake fetches SDL3, Catch2, nlohmann/json, RtMidi, miniaudio, stb and the VST3 SDK. SDL3 is linked statically with its audio subsystem disabled. Audio and MIDI devices stay under the DAW's control.

The Windows desktop detects an interface at startup and supports WASAPI and ASIO. ASIO is optional and is not stored in this repository. See the ASIO section below.

## What to install

1. **Visual Studio 2022**, with the workload **Desktop development with C++**. That provides the MSVC compiler, the Windows SDK (Direct2D, DirectWrite, D3D11, DXGI, WIC, WASAPI), and CMake if you tick it in the installer.
2. **CMake 3.24 or newer.** Visual Studio 2022 ships a new enough CMake. You can also install CMake from https://cmake.org/download/ and leave "Add CMake to the system PATH" on.
3. **Git**, from https://git-scm.com/download/win. Take the defaults so `git` works in a terminal.

Confirm the three tools in **x64 Native Tools Command Prompt for VS 2022** or in a normal terminal where those programs are on the PATH:

```bat
git --version
cmake --version
cl
```

`cl` prints the MSVC version. If `cl` is not found, open the x64 Native Tools prompt from the Start menu instead of a plain Command Prompt.

## Clone

```bat
git clone https://github.com/decksounds13/GHOVLZ-DAW.git
cd GHOVLZ-DAW
```

Use the real repository URL if it differs. The steps after the clone are the same.

## Configure

From the repository root:

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

The first configure compiles nothing. It downloads dependencies and writes `build\GHOVLZ-DAW.sln`. Wait until it prints "Generating done".

## Open it in Visual Studio

Either of these works:

- **File > Open > Folder** and choose the repository root. Visual Studio uses the CMakeLists.txt directly. When it asks for a kit, choose the x64 kit.
- Or double-click `build\GHOVLZ-DAW.sln` (or use **File > Open > Project/Solution**).

The startup project is **GhovlzDAW**. CMake sets that. If Visual Studio starts a different target, right-click **GhovlzDAW** in Solution Explorer and choose **Set as Startup Project**.

## Build and run

In the toolbar set the configuration to **Release** and the platform to **x64**. Then **Build > Build Solution**, or press F5 to build and run.

The program you launch is:

```text
build\bin\RELEASE\GHOVLZ DAW.exe
```

That path is under the `build` directory you created with `-B build`. The folder name is `RELEASE` in capitals because the CMake output directories are set that way for every configuration.

Two VST3 bundles are built next to it for tests and the generic plugin window:

```text
build\VST3\Release\GHOVLZ Test Gain.vst3
build\VST3\Release\GHOVLZ Crash.vst3
```

Each `.vst3` path is a folder. The Windows binary inside the gain plugin is:

```text
build\VST3\Release\GHOVLZ Test Gain.vst3\Contents\x86_64-win\GHOVLZ Test Gain.vst3
```

The crash plugin is only there so the out-of-process scanner can prove it blacklists a plugin that aborts. Do not load it in a host you care about.

The test program and the scanner are:

```text
build\bin\RELEASE\GhovlzTests.exe
build\bin\RELEASE\GhovlzPluginScan.exe
```

From the build directory you can run the tests with:

```bat
ctest --test-dir build -C Release --output-on-failure
```

## Linux

Linux uses SDL3 for the window and events. The software canvas draws into a reusable SDL texture. Install the X11 development packages for desktop testing.

```bash
sudo apt-get install -y ninja-build pkg-config g++ cmake libasound2-dev libx11-dev libxext-dev xvfb fonts-liberation
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build
ctest --test-dir build --output-on-failure
```

The executable is:

```text
build/bin/RELEASE/GHOVLZ DAW
```

Screenshots of every main view:

```bash
"./build/bin/RELEASE/GHOVLZ DAW" --screenshot docs/screenshots
```

## Native desktop checks

CTest runs `native_window` with SDL's dummy video driver. It creates a hidden window and draws the Assistant preview without starting audio or MIDI. Run `GHOVLZ DAW --window-smoke` without the dummy driver to exercise the local display backend. The screenshot command also writes `assistant.png`.

The macOS build selects the Objective-C++ VST3 loader and the SDL window. Treat macOS as experimental until a Mac build and hardware tests pass.

## ASIO

The Steinberg ASIO SDK is not in this repository. Its terms do not allow us to commit the headers, the sources, or a vendored copy. CMake downloads `ASIO-SDK_2.3.4_2025-10-15.zip` into the `build` directory when you configure on Windows. `GHOVLZ_WITH_ASIO` defaults to ON on Windows and OFF everywhere else. The download stays in the build tree.

If you already have the SDK, point CMake at it and it will not download anything:

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DGHOVLZ_ASIO_SDK_DIR=C:\SDKs\ASIOSDK
```

The SDK directory must contain `common\asio.h`, `common\iasiodrv.h` and their supporting headers. Turn the backend off with `-DGHOVLZ_WITH_ASIO=OFF`. The app then uses WASAPI only.

The Windows host enumerates registered ASIO drivers and opens the selected COM interface directly. It uses only the SDK common headers. The driver simulator is compiled exclusively into GhovlzTests. Run the [guitar setup checks](docs/ASIO.md) on real hardware after CTest. Use Settings → Audio setup to override automatic selection. A closed-source release that links ASIO still needs Steinberg's proprietary licence. CI fails if `asio.h`, `iasiodrv.h`, `asiodrivers.cpp`, or the other SDK filenames are ever committed. The check is `python tools/check_no_asio_sdk.py`.

## Licenses that affect the build

- **VST3 SDK 3.8.1** (tag `v3.8.1_build_84`) is fetched by CMake. That tag is MIT, Copyright (c) 2026 Steinberg Media Technologies GmbH. This tree does not use the older 3.7 SDK, which is proprietary or GPL.
- **ASIO SDK 2.3.4** is fetched into the build tree on Windows, or read from `GHOVLZ_ASIO_SDK_DIR`. It is not committed. See `src/audio/AsioBackend.h` and `third_party/NOTICE.md`.
- This is an internal build. Do not redistribute the VST3 SDK or an ASIO-linked binary without checking Steinberg's terms.
