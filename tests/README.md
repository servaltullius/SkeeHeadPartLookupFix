# RaceMenu lookup tests

The Windows x64 test hosts load the release plugin and send SKSE messages. Each host is named
`SkyrimSE.exe` and has the game's version resource. Supply the original RaceMenu DLLs in their
own directories. The host maps each one with `DONT_RESOLVE_DLL_REFERENCES` and never runs its
initialization code.

## Build

From the repository root in a Visual Studio 2022 x64 Native Tools Command Prompt, run

```bat
set "VCPKG_ROOT=%USERPROFILE%\vcpkg"
cmake --preset vs2022-release -B build/rel -DSHLF_BUILD_TESTS=ON "-DSHLF_BUILD_ROOT=%CD%/build/out" "-DVCPKG_INSTALLED_DIR=%CD%/build/vcpkg_installed"
cmake --build build/rel
```

If using an existing installation of the preset's vcpkg dependencies, copy its installed tree
into `build/vcpkg_installed` first and append `-DVCPKG_MANIFEST_INSTALL=OFF` to the configure
command. The test hosts are optional and the default build produces only the plugin.

## Run

From the repository root in PowerShell, set the two input directories and run the suite.

```powershell
$dlls = 'C:\path\to\racemenu-dlls'             # one folder per RaceMenu build, each with its skee64.dll
$addressLibrary = 'C:\path\to\SKSE\Plugins'    # the folder with versionlib-1-6-1179-0.bin
.\tests\run.ps1 -Beta "$dlls\0500_STEAM\skee64.dll" -Steam "$dlls\0420_STEAM\skee64.dll" `
    -Gog "$dlls\0420_GOG\skee64.dll" -Ae "$dlls\041916_AE\skee64.dll" -Se "$dlls\0416_SE\skee64.dll" `
    -AddressLibrary $addressLibrary
```

Use `-BuildDir` to select another Release build directory. The runner exits with an error on
the first failure. Logs and copies of the three 1.5/1.6 Address Library bins go beside the
test executables under `build/rel/tests`. The host redirects the plugin's Documents lookup
there and intercepts its error dialog and process termination calls.

- On 1.7.104 and 1.6.1170, the beta runs its own lookup before patching to record the expected
  pointer for each query. The fixture supplies a case-insensitive string pool and a DataHandler
  with over 10,000 slots. After patching, it compares the returned pointers and counts string
  constructions and releases to distinguish cache answers from original scans.
- The legacy builds run on the matching 1.5.97, 1.6.1170 and 1.6.1179 hosts. Each case checks
  the listener, patch sites, cache log and lookup results. On the three builds with an inlined
  sculpt lookup, the host also calls the installed stub and checks its start index in EBX.
- Negative cases change a checked instruction or PE timestamp in memory on both 1.6 and 1.7.
  The host checks the reason in the log, verifies the entire code section stayed intact, and
  sends the remaining messages. A 0.4.x DLL on 1.7 also exercises the legacy runtime guard.

These tests exercise the DLL and SKSE listener ABI. Face geometry and save loading require the game.
