# CI and multiplatform delivery
*[Français](ci-et-build-multiplateforme.md) | [English](ci-et-build-multiplateforme_en.md)*

## Workflows

| Workflow | Role |
| --- | --- |
| [ci.yml](../../.github/workflows/ci.yml) | Selects tests for changes on feature branches and validates `dev`. Native jobs cover Windows x64, Ubuntu x64, macOS arm64 and macOS Intel. |
| [main.yml](../../.github/workflows/main.yml) | Verifies the production snapshot against the tested `dev` commit, then builds and smoke-tests the declared production configurations. |
| [delivery.yml](../../.github/workflows/delivery.yml) | Prepares downloadable production packages for eligible `dev` and `main` runs. |
| [release.yml](../../.github/workflows/release.yml) | Builds the declared release matrix and optionally publishes the verified artifacts after approval. |

CI evidence on a feature branch consists of logs and test results. Downloadable
application packages are prepared from `dev` or `main`. The exact production
and published configurations are maintained in
[delivery-targets.json](../../packaging/delivery-targets.json).

## Build and package dependencies

The application uses C++17, CMake 3.21 or newer, Qt 6.8 or newer, and LibTIFF.
LibRaw enables RAW decoding. Windows uses MSVC x64 and vcpkg. An optional
ONNX Runtime build provides the two AI features. The Windows beta release
packages the matching runtime and models with the application.

Image-processing kernels are provided by `src/image/` since
`v0.7.128-beta`. OpenCV was used in earlier application builds and remains
in some Python research environments. The app, C++ tests and deployment
scripts use the internal image layer. Reproducing an older benchmark
requires the source and dependencies pinned by its evidence.
[Image-layer migration](roadmap-couche-image-sans-opencv.md)

| Target | Build notes |
| --- | --- |
| Windows x64 | MSVC 2022, Qt 6.8.3 in CI, vcpkg from the repository's pinned setup. Standalone builds can also produce the Inno Setup installer. |
| Ubuntu 24.04 x64 | CI uses the Qt 6.8.3 SDK. The standalone archive bundles application dependencies and retains system ABI dependencies. |
| macOS arm64 and Intel | Native tests and system builds use each architecture's tools. Consult the delivery policy for publication coverage. Homebrew no longer ships prebuilt packages for Intel, so Intel CI uses the Qt SDK in both modes and builds only LibRaw from source. Intel is not a stable-release target (decision of 14 December 2026); contributors who need it are welcome to maintain it through pull requests. |
| Debian, Fedora and Arch | The distribution workflow builds against each selected system environment. Its container smoke test and a clean desktop test cover different behavior. |

A **standalone** package includes the Qt runtime, QML modules and application
libraries needed by the chosen build. A **system** package expects compatible
libraries to be installed. A clean-directory startup test catches missing
libraries and QML imports. Supported desktop configurations still need a
user-machine test.
[Windows standalone build](build-windows-standalone_en.md) ·
[Deployment notes](../../packaging/README.md)

## Promotion and publication

The production tree on `main` is a filtered snapshot of a tested `dev`
commit. `release-manifest.json` records the source SHA, the path allowlist
and the full CI run. Delivery from `main` requires two successful runs
on the exact commits, one for the source `dev` and one for production
`main`.

Builds use the source `dev` commit in production mode
(`BUILD_TESTING=OFF` and `IPR_BUILD_TOOLS=OFF`). The publish job checks the
existing release tag, expected artifacts and SHA-256 sums before publishing
the verified files. The `release-` tag belongs to the promoted `main`
commit. The separate validation tag belongs to `dev`.

Release packages contain dependency notices and provenance. Third-party
camera profiles and local photo corpora stay outside the public artifacts.
Windows signing and the clean-machine stable release recipe are tracked in
the [stable roadmap](roadmap-stable.md).
