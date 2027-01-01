# Copilot instructions for Gempyre

## Build, test, and validation

Gempyre is a CMake project. From the repository root, configure and build an in-tree development build with:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Use `Release` instead of `Debug` for the CI-style build. The top-level project enables the library, affiliates, tests, and examples by default when Gempyre is the main project. To build only the installed library, use the same configure command with:

```bash
-DHAS_AFFILIATES=OFF -DHAS_TEST=OFF -DHAS_EXAMPLES=OFF
```

The default websocket implementation is libwebsockets. If that dependency causes a platform-specific build problem, configure with `-DUSE_LIBWEBSOCKETS=OFF` to use the alternate websocket backend.

Run the test programs produced by the build:

```bash
build/test/unittests/unittests
build/test/apitests/apitests --verbose
```

Both test targets use GoogleTest. Run one test or test suite with the GoogleTest filter passed to the executable, for example:

```bash
build/test/unittests/unittests --gtest_filter=TimeQueueTest.*
build/test/apitests/apitests --gtest_filter=UiTest.SomeTest
```

CTest discovery is also configured, so the complete discovered test set can be run with:

```bash
ctest --test-dir build --output-on-failure
```

The CI workflow additionally verifies installation on Linux and macOS by building the library with tests/examples/affiliates disabled, installing it, then configuring and running `test/lib_test` against the installed package. The relevant local pattern is:

```bash
cmake -S . -B clean_build -DNO_INSTALL_TEST=1 -DCMAKE_BUILD_TYPE=Release \
  -DHAS_AFFILIATES=OFF -DHAS_TEST=OFF -DHAS_EXAMPLES=OFF
cmake --build clean_build
cmake --install clean_build --prefix clean_install
cmake -S test/lib_test -B lib_test_build -DCMAKE_PREFIX_PATH="$PWD/clean_install"
cmake --build lib_test_build
lib_test_build/lib_test --no-ui
```

There is no separate formatter or linter target in the repository. Optional CMake validation switches include `-DPEDANTIC_WARNINGS=ON`, `-DSANITIZER=ON`, and `-DSANITIZER_THREAD=ON` (the two sanitizer modes are mutually exclusive). Documentation generation is enabled by the Linux CI configuration with `-DDOXYGEN=1`.

## Architecture

- The root `CMakeLists.txt` selects platform/compiler definitions and feature options, then composes `gempyrelib`, `affiliates`, `test`, and `examples`.
- `gempyrelib` is the public C++ library. Public headers live in `gempyrelib/include`; implementation is split between UI/event handling under `src/appui`, shared data/graphics/utilities under `src/common`, and platform/socket backends. The library is static by default; defining `GEMPYRE_SHARED` builds a shared library.
- A Gempyre application keeps behavior in C++ and presentation in HTML/CSS/JavaScript. `Gempyre::Ui` owns the session, `Gempyre::Element` maps C++ objects to DOM elements and subscriptions, and `CanvasElement` adds canvas drawing. UI traffic is transported through a websocket server to either a browser/system UI or the Python webview client.
- `gempyrelib/js/gempyre.js` and the selected UI launcher (`py/pyclient.py` or `conf/gempyre_default.conf`) are embedded into a generated C++ header. Application HTML and other assets are embedded the same way through `gempyre_add_resources` in `scripts/gempyre.cmake`, which invokes `scripts/genStringResource.py`.
- The websocket implementation is selected in `gempyrelib/cmake`: libwebsockets is the normal default, while uwebsockets remains an alternative. JSON, lodepng, GoogleTest, and socket dependencies are fetched/configured by CMake rather than vendored as normal source.
- `test/unittests` exercises internal/core behavior. `test/apitests` exercises the public API with embedded HTML and, where supported, a mock browser. `test/install_test` and `test/lib_test` validate consumption of an installed Gempyre package.
- Examples are independent CMake applications. Most generate an embedded resource header and link the in-tree library; installed consumers should instead use `find_package(Gempyre REQUIRED)`, `include(gempyre)`, `gempyre_add_resources(...)`, and `gempyre::gempyre`.

## Repository-specific conventions

- Do not modify source code or build configuration without explicit user permission. When permission is not given, limit work to analysis, documentation, or the specifically requested non-code artifact.
- Keep the minimum language level at C++17. The public API uses `std::string_view` where supported, lightweight copyable `Gempyre::Element` handles, and event callbacks that explicitly request the event properties they need.
- Treat HTML element IDs and embedded resource paths as part of the C++/UI contract. New UI assets should be listed in `gempyre_add_resources`; do not hand-edit generated headers under build directories or `src/generated`.
- Follow the existing per-target CMake pattern: define the executable, call `gempyre_add_resources` for UI assets, add the generated include directory through that helper, and link the Gempyre target. In-tree examples/tests commonly use the target-file and `gempyre_libs` target properties; installed applications use `gempyre::gempyre`.
- Platform behavior is selected through CMake variables and compile definitions such as `USE_PYTHON_UI`, `USE_LIBWEBSOCKETS`, `RASPBERRY`, `EMSCRIPTEN`, `CLIENT_DIALOGS`, and `GEMPYRE_SHARED`. Preserve the existing platform branches when changing backend or installation code.
- The default UI launcher is platform-dependent: Raspberry/Windows use `gempyre_default.conf`; other desktop builds use `pyclient.py`. A project resource named `gempyre.conf` can override launcher commands with OS-specific prefixes such as `win`, `linux`, `macos`, `raspberry`, or `other`.
- Canvas operations are asynchronous. Code that depends on draw ordering should combine operations or use `CanvasElement::draw_completed()` rather than assuming successive draw calls complete synchronously.
- Elements removed indirectly by replacing parent HTML or removing a parent should handle `Event::REMOVED` and call `Element::remove()` when subscribed handlers need explicit cleanup.
- Keep generated/build output out of source changes. The repository ignores normal CMake build trees, generated resources, and compiled artifacts; make source changes in `gempyrelib`, `test`, `examples`, `affiliates`, or `scripts` instead.
