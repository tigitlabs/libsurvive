# Agent Instructions for libsurvive

## Project Shape

- libsurvive is a C/C++ tracking library for SteamVR Lighthouse/Vive devices. Start with [README.md](README.md) for user-facing setup and [docs/architecture.md](docs/architecture.md) for the data pipeline.
- Core library code lives in [src/](src/). Public headers live in [include/libsurvive/](include/libsurvive/).
- Device inputs are plugin-style drivers in `src/driver_*.c`; position solvers are posers in `src/poser_*.c`. Poser authoring details are in [docs/writing_a_poser.md](docs/writing_a_poser.md).
- Bundled dependencies and portability helpers live in [redist/](redist/). Internal math libraries live in [libs/cnmatrix/](libs/cnmatrix/) and [libs/cnkalman/](libs/cnkalman/).
- Python packaging uses scikit-build; see [setup.py](setup.py) and [pyproject.toml](pyproject.toml).

## Build and Test Commands

- Default local build: `make`. This creates `bin/`, configures CMake with `-DCMAKE_BUILD_TYPE=RelWithDebInfo`, then runs `cmake --build . -j 4`.
- Clean the Makefile build: `make clean`.
- Install from the Makefile build: `make install`.
- Manual CMake build with tests: `cmake -S . -B bin -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_TESTS=ON && cmake --build bin -j 4`.
- Run tests after configuring with `-DENABLE_TESTS=ON`: `ctest --test-dir bin --output-on-failure`.
- The `run_all_tests` target also exists, but it may clone `libsurvive-extras-data` during configuration/build, so expect network access to matter for replay tests.

## Coding Conventions and Pitfalls

- Preserve the existing C style in touched files. The project uses C11 at the root, GNU99 flags on Unix, and C++ for selected drivers/tools.
- Do not assume scalar precision. Use the project `FLT` type and related formatting macros; precision is controlled by build definitions such as `CN_USE_FLOAT`, `USE_FLOAT`, and `USE_DOUBLE`.
- Do not hand-edit generated math outputs such as `src/generated/*.gen.h`; change the generating Python sources under `src/generated/*.py` or the relevant cnkalman/cnmatrix code instead.
- Static builds define `SURVIVE_DISABLE_PLUGINS`, so do not expect dynamic plugin loading when `-DBUILD_STATIC=ON` is used.
- Symbols are hidden by default on Unix. Public API additions need the existing export macros, not plain external declarations.
- Keep platform differences in mind: Unix normally uses libusb and can build UDP/usbmon plugins when dependencies are present; Windows paths use NuGet/Visual Studio support and different plugin loading.
- Lower-level callbacks can run on data collection threads. Avoid expensive work in hook paths unless the existing code already queues or isolates it.

## Where to Look First

- High-level API examples: [api_example.c](api_example.c) and [include/libsurvive/survive_api.h](include/libsurvive/survive_api.h).
- Lower-level hooks and types: [include/libsurvive/survive_hooks.h](include/libsurvive/survive_hooks.h) and [include/libsurvive/survive_types.h](include/libsurvive/survive_types.h).
- Driver and poser registration patterns: [src/survive_driverman.c](src/survive_driverman.c), `src/driver_*.c`, and `src/poser_*.c`.
- Build options and plugin lists: [CMakeLists.txt](CMakeLists.txt) and [src/CMakeLists.txt](src/CMakeLists.txt).