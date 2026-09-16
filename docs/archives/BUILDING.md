# Building

1. Install Visual Studio 2022 C++ tools, the Windows SDK, CMake, Ninja, Git, Git LFS, Python, and optionally DXC.
2. Open a Visual Studio Developer PowerShell so MSVC environment variables are set.
3. From the repository root run:

```powershell
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

Release uses the same commands with `release`. `scripts/check_environment.ps1` reports tool paths and versions. `scripts/build.py` is a convenience wrapper; it does not hide CMake or Ninja.

For a clean local verification, remove only `build/dev` and `build/release`, then configure, build, test, run the benchmark, and compile `assets_source/test_asset.txt`.
