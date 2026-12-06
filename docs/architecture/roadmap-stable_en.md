# Stable roadmap — IPR v1.Y.X

<!-- translation-source: docs/architecture/roadmap-stable.md; sha256: 2540db954514468742c1dc404c896f0d955e7b573f9343718d1a72b1a29092c5 -->

*[Français](roadmap-stable.md) | [English](roadmap-stable_en.md)*

**Status as of November 29, 2026.** The beta is closed. This plan starts
from the final beta, `v0.9.154-beta`. The prerelease was published on
`dev` (`1a78c8e`) and promoted from the fully tested `dev` commit
`2ad7986` to `main` (`b6ec60c`) as `release-v0.9.154-beta`.
The Windows standalone ZIP and installer include ONNX Runtime and the
denoising and object detection models. B6 (click-based object selection)
and B9 (HDR merge) are available and partly validated.
[#43](https://github.com/KimntexX/IPR/issues/43) ·
[#42](https://github.com/KimntexX/IPR/issues/42)

The first stable release proceeds **in small batches**, in the order set
out in Section 3. It covers the Canon cameras the project owner currently
uses with IPR, the **EOS 60D (CR2) and EOS R6 Mark III (CR3)**. Section 4
lists the remaining work for these cameras by release priority.
[Main release](https://github.com/KimntexX/IPR/releases/tag/release-v0.9.154-beta) ·
[v0.9.154-beta prerelease](https://github.com/KimntexX/IPR/releases/tag/v0.9.154-beta)

[Beta roadmap](roadmap-beta.md) ·
[Validation matrix](../validation/matrice-validation.md) ·
[Releases](https://github.com/KimntexX/IPR/releases)

## 1. Work beyond the beta batches

| Area | Available at the beta baseline | Remaining work for the stable release |
| --- | --- | --- |
| Public downloads and updates | GitHub Releases with packages and checksums from the release pipeline | A bilingual site on the Raspberry Pi at `ipr.drive-photo.fr`, verified links and checksums, an optional update check, and a form for voluntary contributions. [#35](https://github.com/KimntexX/IPR/issues/35) · [#36](https://github.com/KimntexX/IPR/issues/36) |
| Windows installation | Per-user Inno Setup installer in CI, with checks for installation, upgrade, and removal. Portable ZIP. | Authenticode signing under a verified publisher identity, a download test on a clean Windows installation, upgrade tests, and checks of the bundled models. Evaluate Microsoft Store distribution in parallel if installation without a SmartScreen warning on the first download is required. [#33](https://github.com/KimntexX/IPR/issues/33) |
| Linux and macOS compatibility | Standalone Linux package targeting Ubuntu 24.04, as documented. macOS packaging is still under development. | Define the supported distributions and architectures, test on clean systems, and qualify, sign, and notarize the macOS package before publication. [Packages](../../packaging/README.md) · [#20](https://github.com/KimntexX/IPR/issues/20) |
| Camera noise | Bundled R6 Mark III catalog entry, estimator for compatible individual photos, and an `Estimated` status in the neural denoising workflow. `build_noise_laws.py` converts existing measurements. | Local capture and calibration assistant, reusable noise model per camera and RAW mode, rejection thresholds, qualification of a second camera using CR2, and documentation of how each denoiser uses the model. [#32](https://github.com/KimntexX/IPR/issues/32) · [#34](https://github.com/KimntexX/IPR/issues/34) · [#35](https://github.com/KimntexX/IPR/issues/35) |
| Color and lens profiles | RAW calibration and a DCP/LCP engine. The beta could read Adobe color profiles installed locally. | Measure IPR color profiles on charts for the selected cameras, provide a workflow for creating profiles, validate against held-out scenes, and decide how to distribute lens corrections. [#26](https://github.com/KimntexX/IPR/issues/26) · [#38](https://github.com/KimntexX/IPR/issues/38) · [#39](https://github.com/KimntexX/IPR/issues/39) |
| Documentation, interface, and support | User manuals, technical documentation, and a validation matrix. | French and English interface, language selector, translated errors and help tips, manuals aligned with the released build, and a way to share diagnostic information on request. [#17](https://github.com/KimntexX/IPR/issues/17) · [#37](https://github.com/KimntexX/IPR/issues/37) |
| Interoperability and rendering reliability | DNG export verified in Lightroom. Regression evidence and validation matrices. | Test opening and rendering in Photoshop and DxO before claiming support. Exercise recipe and asset migration, cancellation, and disk-full conditions. Report the scope confirmed by tests. [#9](https://github.com/KimntexX/IPR/issues/9) · [#21](https://github.com/KimntexX/IPR/issues/21) · [#40](https://github.com/KimntexX/IPR/issues/40) |

## 2. Proposed scope for the first stable release

- **Windows x64 takes priority**, with an installer and a portable ZIP.
  Keep Linux in the first stable release if the package passes acceptance
  testing on the stated target. Decide separately for Apple Silicon and
  Intel macOS according to the test evidence and the ability to support each.
- **Validate every released panel on the 60D and the R6 Mark III**. Obtain
  the project owner’s approval before the first stable tag. These are the
  two cameras in scope for v1.
- The project owner no longer owns the **R7** as of October 24, 2026,
  so it is outside v1 acceptance testing. The existing files at ISO 12800
  and above remain available as a fixed research corpus. The **2000D**,
  **6D Mark II**, and **R5** can join a later stable release when their
  corpora are available and the project owner approves.
- Fix the supported capture modes for each camera (full RAW, C-RAW, or
  other available variants), ISO ranges, reference lenses, and available
  editing panels. Decoder compatibility, availability of a color profile,
  and camera noise qualification each require their own evidence.
- Deliver the local noise qualification assistant. IPR's base styles
  for the two cameras are delivered (Section 4, #39). Keep
  conventional processing available when acceleration or a compatible
  neural model is unavailable. Measure image quality on the reference
  machine, then test the basic workflow on a less capable system.

At the scoping milestone, record the agreed scope and the evidence
required in each cell of the validation matrix. Publish consistent
limits for formats, RAW modes, platforms, acceleration, and third-party
export support in the interface, manual, and download page.

## 3. Priorities for the first stable release

The project owner set this order on November 29, 2026. Each batch follows
the project’s usual cycle of design and tests, implementation, measurement,
review, and owner validation before merging into `dev`. Close completed
issues or update them to reflect remaining improvements (Section 4).

| Order | Batch | Scope | Completion criteria |
| --- | --- | --- | --- |
| P1 | **Validate the removal of OpenCV** | Repeat O6 photographic validation on 60D and R6 Mark III scenes for tone, detail, optics, geometry, stacking, and panoramas. Add JSON evidence for blur and resampling, where output is no longer bit-exact. Establish linear and cubic warp references, compare geometry previews and exports, verify masks after geometry, and validate coarse stacking alignment. Run the initial ASan and UBSan pass and finish O5 documentation. [#29](https://github.com/KimntexX/IPR/issues/29) · [#31](https://github.com/KimntexX/IPR/issues/31) | Versioned evidence, visual review by the project owner, and #29 and #31 closed or reduced to improvements such as Lanczos performance or SIMD. |
| P2 | **Camera noise qualification** | Implement the Section 6 workflow in the app and support use outside the development tree. Port the estimator to C++ in a shared noise map used by conventional and AI denoising. Show Qualified or Estimated in the noise panel and provide capture instructions. The 60D model was qualified on November 13 on 136 RAW files from ISO 100 to 6400. Add it to `config/noise-laws.json` after the project owner’s decision. Bring in the work from `patch_noise` and `patch_noise_algorithm` (Section 5). [#34](https://github.com/KimntexX/IPR/issues/34) | Reproducible qualification for the R6 Mark III and 60D in IPR. Local profiles can be saved, imported, and disabled. All consumers of the noise model are tested. |
| P3 | **Make `ImageEditor` an orchestrator** | `imageeditor.cpp` has 4,168 lines, up from roughly 2,800 in October. Move pixel processing and duplicated utilities into `.h` and `.cpp` modules with small interfaces. Keep orchestration in `ImageEditor` and address redundancies C-15 to C-23 in the November 1 audit. P1 establishes the rendering references first. P4 to P8 depend on editor properties. | Tests written before the refactor, pixel-identical renders and exports on 60D and R6 Mark III scenes, and no performance regression at eight threads. |
| P4 | **Preferences panel** | Reorganize `PreferencesDialog` into Appearance, Interface, and Advanced RAW panes to accommodate language (P5), help tips (P8), AI features, and later an update check. Review current usability issues with the project owner at the start. [#36](https://github.com/KimntexX/IPR/issues/36) | Workflow approved by the project owner and QML tests updated. |
| P5 | **English interface** | Qt Linguist integration, translatable QML and C++ text, system language by default with a preferences override, locale-aware numbers, and a test for untranslated source strings. Extend the manuals and website. [#37](https://github.com/KimntexX/IPR/issues/37) | The project owner has reviewed the entire app in French and English. |
| P6 | **Remove the Signed RAW option** | Replace the experimental checkbox with automatic selection, as decided on October 31. Cameras with validated IPR development (60D and R6 Mark III) use signed development. Other cameras use unsigned development. Continue to read the recipe’s `developmentMode` field. Decide how to open an existing unsigned recipe for a known camera while preserving edit history. [Setting.qml](../../src/qml/Setting.qml) | Automatic selection tested per camera, recipe migration tested, and the render reviewed by the project owner. |
| P7 | **Review user-facing messages** | Review histogram guidance and the Exposure ± EV label. Translate technical errors into explanatory messages and keep raw details in the log. Report the actual cause of AI failures, such as a missing model, an unqualified camera, or a resource limit. Review rejection messages with the project owner. [#17](https://github.com/KimntexX/IPR/issues/17) · [#37](https://github.com/KimntexX/IPR/issues/37) | Messages reviewed by the project owner, with corresponding QML tests updated. |
| P8 | **Help tips** | Give each button and slider a brief description of its effect. Show it after two seconds of mouse rest on the control and hide it on movement or exit. Enable tips by default with a switch in Interface preferences. Use a shared QML component and translatable text. | All controls covered. Delay and opt-out tested. Usability reviewed by the project owner. |

**Status on December 5, 2026.**

- **Merged into `dev` after the owner's review** — P2, P3
  ([#77](https://github.com/KimntexX/IPR/issues/77)) and P4 through P8.
- **P3** stops at 2,235 lines for v1 and preserves the QML contract.
  Moving the 36 adjustments out of the editor is planned after v1.
- **P1** — the measurements and the owner's review are complete. The owner
  approved 81 of 86 cases, rejected none and requested no rendering changes.
  The whites, blacks and tone curve of `6V1A0032` and the two 60D stacks were
  inconclusive. Further captures are needed for lateral fringing correction,
  an R6 Mark III vertical panorama and a 60D burst.

Distribution, color, and photographic acceptance testing continue in
parallel where the dependencies in Section 8 allow.

**Getting Started, December 6, 2026.** The first-photo guide, open and export
actions and Clone guidance are in `dev` (`v0.9.186-beta`). A usability test
with three new users remains pending.
[UI tracking](suivi-raccordements-ihm.md#prise-en-main--6-décembre-2026).

## 4. Open issues for the 60D and R6 Mark III

*“Blocking” column updated on December 5, 2026.*

**Release blocker** covers incorrect results, data loss, crashes, shipped
features without validation on either camera, and stable-release requirements.
**Improvement** covers quality, usability, latency, close Lightroom parity,
and third-party compatibility that IPR has yet to claim. These can follow
v1 in a later `v1.Y`. **After v1** covers new features and additional cameras.
Items marked **Decision pending** require the project owner’s decision.

| Issue | v1 blocker | Improvement | After v1 |
| --- | --- | --- | --- |
| [#9](https://github.com/KimntexX/IPR/issues/9) Third-party DNG | — | Photoshop, DxO, and `dng_validate`. State verified Lightroom compatibility. | — |
| [#10](https://github.com/KimntexX/IPR/issues/10) Temperature | — | Blues around 2000 K | — |
| [#11](https://github.com/KimntexX/IPR/issues/11) Exposure | — | Beyond ±2 EV | — |
| [#12](https://github.com/KimntexX/IPR/issues/12) Contrast | — | Per-image pivot | — |
| [#13](https://github.com/KimntexX/IPR/issues/13) Sharpening | — | Detail control and the effect of masking on texture | Sharpening U-Net (Section 8) |
| [#14](https://github.com/KimntexX/IPR/issues/14) Noise | — (visual review complete. The owner decided on December 5 to keep IPR's response.) | Compare luminance with a Lightroom export | Retrain the model or offer a larger v2 model in the interface |
| [#17](https://github.com/KimntexX/IPR/issues/17) Histogram | — (texts delivered with P7 and P8) | — | — |
| [#20](https://github.com/KimntexX/IPR/issues/20) macOS | — | — | macOS packages |
| [#21](https://github.com/KimntexX/IPR/issues/21) B0 foundations | — (former recipes, `.ipr-data`, and preview parity settled on December 3) | VRAM budget | Multiple-source recipes |
| [#22](https://github.com/KimntexX/IPR/issues/22) Geometry | — (grid confirmed on December 3) | Final preview after a rotation (0.35–1.2 s) and vignetting after cropping | — |
| [#23](https://github.com/KimntexX/IPR/issues/23) Stacking | 60D series | Turbulence pass, depth boundaries, moving subject, temporary folder, and choice of reference | Multiple-source recipes, sharpening by area, and focus stacking |
| [#24](https://github.com/KimntexX/IPR/issues/24) Masks | — | Latency with 16 masks, radial angle handle, and local denoising before the profile | Panel design (target to be defined), color ranges, and model-generated masks |
| [#25](https://github.com/KimntexX/IPR/issues/25) Panorama | True vertical panorama and full-frame R6 Mark III series | Filling ground and vegetation and handling local parallax | Generative fill (#27), edge warping, recipes, and HDR panorama |
| [#26](https://github.com/KimntexX/IPR/issues/26) Lenses | Check the Sigma 70-200 on a photo with detail up to the corners | — | IPR lens profiles (with #39) |
| [#27](https://github.com/KimntexX/IPR/issues/27) Generative U-Net | — | — | Entire feature |
| [#28](https://github.com/KimntexX/IPR/issues/28) Retouch | Review of reconstructions on a line, a thin edge, and a large area | Limited evidence for large areas | Generative reconstruction |
| [#29](https://github.com/KimntexX/IPR/issues/29) OpenCV removal | O6 remains partial. Check lateral fringing correction and an R6 Mark III vertical panorama. | SIMD | — |
| [#30](https://github.com/KimntexX/IPR/issues/30) Straightening | — (trials accepted on December 3) | Stability on facades and interiors and rejection rate. MobileSAM and EfficientSAM weight licenses are out of scope while those weights are excluded from distribution. | — |
| [#31](https://github.com/KimntexX/IPR/issues/31) Warping | — (reference tests, preview/export, masks and coarse alignment verified in P1) | Measure the Lanczos kernel alone under matching conditions | — |
| [#32](https://github.com/KimntexX/IPR/issues/32) AI denoise | — (AI preferred on five of seven unseen scenes and rejected on none, December 5) | CPU processing time (warning shown) | CUDA, Core ML, and ONNX Runtime for Linux and macOS |
| [#33](https://github.com/KimntexX/IPR/issues/33) Installer | Test installation, upgrade, removal, and included models on clean Windows | Authenticode signing and Microsoft Store distribution | Other platforms |
| [#34](https://github.com/KimntexX/IPR/issues/34) Noise qualification | Independent session following the protocol | — | — |
| [#35](https://github.com/KimntexX/IPR/issues/35) Qualification contributions | — | Submission form, validation, and conversion into a PR | — |
| [#36](https://github.com/KimntexX/IPR/issues/36) Website and updates | — | Website, downloads, and update checks | — |
| [#37](https://github.com/KimntexX/IPR/issues/37) Languages | Check of the whole application in English | — | — |
| [#38](https://github.com/KimntexX/IPR/issues/38) DCP black rendering | — | Very dark scenes (IMG_7217) | Other cameras lacking the tag |
| [#39](https://github.com/KimntexX/IPR/issues/39) IPR profiles | None: the IPR Neutral, Standard and Vivid styles of the 60D and R6 Mark III are in the application, accepted by the user on December 4 | IPR profiles of the 60D and R6 Mark III, creation tool | Other cameras |
| [#40](https://github.com/KimntexX/IPR/issues/40) HDR exposure | — | Initial exposure when opening a merged DNG | — |
| [#41](https://github.com/KimntexX/IPR/issues/41) Segmentation | — | Edge quality (omissions, spill, fine details) and gesture-guided model | 85% target against human references, lifted-shadow view, and automatic sky and subject selection (D5, assigned to Codex alongside the priority batches) |
| [#42](https://github.com/KimntexX/IPR/issues/42) HDR merge | — (v1 ships the current merge, decided on December 3) | Audit high-contrast, handheld and moving-subject series. The sunset sequence was checked on both cameras on December 5. | DNG in Photoshop and DxO, opening Lightroom HDR DNG (JPEG XL), and HDR panoramas |
| [#43](https://github.com/KimntexX/IPR/issues/43) Click-based object selection | — | Large reconstructions, healing on fine edges, and fine detail in large photos with a second local analysis pass | — |
| [#77](https://github.com/KimntexX/IPR/issues/77) Editor orchestration (P3) | — (closed for v1 on December 5) | — | Move the 36 adjustments, which changes the QML contract |
| [#78](https://github.com/KimntexX/IPR/issues/78) Teleconverters | — (the owner has none) | Detect the lens and teleconverter pair, use its specific profile when available, and measure it with the assistant | — |

During the next issue updates, mark work that has already shipped in #28
(area follows geometry and click-based object selection), #32 (estimator
for unqualified cameras), #38 (Adobe Standard removed November 15), and
#41 (click-based selection shipped in B6).

## 5. Other items to track

- **Branches awaiting integration into `dev`.** Decide for each whether
  to integrate, archive, or discontinue the work. Keep the branches.

  | Branch | Contents | Proposal |
  | --- | --- | --- |
  | `patch_noise`, `patch_noise_algorithm` | Shared noise map, single-RAW estimator, and 60D read noise | The P2 engine and both camera profiles are in `dev`. An independent session remains pending. |
  | `patch_noise_neural` (`8009a31`) | 60D qualification, measured versus estimated noise model, 60D fine-tuning | Select useful 60D evidence and reproducible P2 procedures. The estimator and neural pipeline are in `dev`. Fine-tuning and its measures remain on the research branch. |
  | `patch_neural_restoration` (`551b319`) | Beta U-Net training, export and qualification | Keep the research branch. Reuse references, the weight loader and evaluation methods for the sharpening pilot as needed. |
  | `patch_raw_bench` (`8ec381f`) | RAW, noise and chroma comparisons around the DCP, and tests after separating LibRaw | Archive the studies. Port individual benches when a new qualification requires them, with links to their historical evidence. |
  | `patch_cfa_path_bench` (`473a1a1`, local) | Conventional comparison for the neural study, still using `cv::Mat` | Keep it local. Port it to `ipr::Image` if a new qualification compares both pipelines using the same CFA signal. |

- **Windows package checksums.** Since December 5, `write_checksum` in
  [ci.py](../../scripts/ci.py) writes LF line endings on every platform.
  This applies to packages, the installer and release provenance.
  `sha256sum -c` can verify these files directly.
- **English roadmap.** The translation follows the same `patch_documentation`
  workflow as other English documentation. [French roadmap](roadmap-stable.md)
- **Release validation summary.** The summary formerly listed the R7 as
  covered. The corrected `dev` version will reach `main` with the next
  promotion.

## 6. Camera noise qualification assistant

### User workflow

1. Open **Qualify Camera Noise** in IPR. The assistant presents the
   capture protocol and asks for a folder of RAW files. It identifies the
   make, model, RAW mode, and ISO, then lists the series found and the
   captures still needed.
2. For each ISO setting, provide **eight dark frames with the lens cap on**
   and pairs of uniform flats at **seven to eight usable exposure levels**.
   The protocol specifies steady continuous light, fixed framing, and which
   camera settings to disable. Record thresholds and exceptions, and list
   which exposures to repeat when they drift.
3. Run the measurement locally as a cancellable task. Show the measurements
   used, ISO coverage, rejected captures, and reasons. Validate using held-out
   darks and flats. For neural rendering, also test real scenes with fine
   detail and shadows.
4. Save a **local noise profile** after validation. Show its provenance and
   limits. Support import, export, and disabling. IPR builds a noise map
   $\sigma$ for each photo based on its signal.

### Engine and evidence

- Use the RAW mosaic after black subtraction and before demosaicing. Fit
  the variance model $\sigma^2(s)=a\max(s,0)+b$ for each Bayer site and ISO.
  Use the differences between illuminated pairs to estimate temporal variance
  while checking exposure drift. Dark frames independently measure read
  variance. Check the structure of the residuals and differences between
  RAW modes.
- Check uniformity, drift, clipping, repetitions, the number of accepted
  levels, fit quality, and uncertainty. Verify the units at the boundary
  between sensor DN and normalized signal. Interpolate within qualified,
  compatible ranges. Document the limits for fixed and correlated noise.
- Identify each photo’s noise model as **IPR catalog**, **local profile**,
  **per-photo estimate**, or **unavailable**. Define and test how IPR resolves
  official and local profiles for the camera, RAW mode, and ISO. Keep the
  previous profile when qualification fails. For an incompatible RAW file,
  explain why and keep the basic processing available for that format.
- Test R6 Mark III reproducibility first, then transfer to the 60D.
  Compare the per-photo estimate, local profile, and reference model on
  held-out captures. Measure rendering, residuals, and processing time in
  IPR. Connect each conventional and neural consumer after verifying how
  it interprets the model.
- Save qualification measurements in a versioned JSON report. The user
  can preview and export a separate JSON contribution and optionally
  submit it to `ipr.drive-photo.fr`. The package contains make, model,
  firmware, RAW mode, ISO, measured parameters, and check results. RAW files,
  personal paths, serial numbers, and GPS coordinates stay on the device.
  The local tool works offline. A maintainer reviews submissions before
  adding them to the IPR catalog.

[Noise protocol](../validation/protocols/protocole-bruit.md) ·
[Qualification](https://github.com/KimntexX/IPR/issues/34) ·
[Catalog contribution](https://github.com/KimntexX/IPR/issues/35)

## 7. Distribution, installation, and updates

### Raspberry Pi website and contributions

Host the French and English website on the Raspberry Pi at
`https://ipr.drive-photo.fr`. List operating-system requirements,
qualified cameras, and the stable and beta channels. Keep large
downloads on GitHub Releases. Display the exact artifact’s size,
version, and SHA-256. Generate the update manifest from the qualified
release. **Check for Updates** and the optional periodic check read the
manifest over HTTPS. The user chooses when to download and install.
IPR continues to work when the Pi is unavailable.

Before going live, check DNS management for `drive-photo.fr`, public
connectivity, and automated TLS renewal. Choose direct public access
or an HTTPS relay based on the ISP’s addressing. Isolate the website
from the existing photo storage with a dedicated account and a separate
data directory. The web service account should have access only to its
own files. Test access from another network, restart, and recovery.
[TLS validation with Let’s Encrypt](https://letsencrypt.org/docs/challenge-types/)

The form accepts only IPR contribution JSON with a supported version
and size limit. The service validates the schema and values, places
the submission in a private queue, and returns a receipt. Set a rate
limit, detect duplicates, and publish the retention period. A maintainer
checks the results, capture conditions, and parameter consistency before
including a submission in the catalog. Test valid submissions, rejections,
and recovery after an outage. Allow the form to be disabled independently
of the download page.

### Windows trust and installation

Keep Inno Setup and the portable ZIP. Require a **timestamped Authenticode
signature** from an authority Windows trusts, using the confirmed publisher
identity. Sign IPR executables distributed in the ZIP and installer, and
sign the installer and uninstaller. Protect the signing key, keep the same
publisher identity across releases, and calculate checksums after signing.
Release CI checks the trust chain, publisher name, and timestamp. Publish
only candidates that pass these checks.

Compare Azure Artifact Signing with a code-signing certificate for the
chosen certificate holder. At this roadmap’s baseline, Microsoft offers
Public Trust to eligible EU organizations and limits individual enrollment
to the United States and Canada. Start identity verification during scoping
to account for issuance lead time. [Azure Artifact Signing eligibility](https://learn.microsoft.com/en-us/azure/artifact-signing/quickstart)

SmartScreen may still warn when a signed binary or its publisher has little
reputation, including with an EV certificate. If a warning-free first
download is a launch requirement, evaluate a Microsoft Store channel
alongside the website installer in S1. Check certification and packaging
requirements. [SmartScreen and Microsoft Store distribution](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation)

On a clean Windows installation, download the artifact from the site and
check the publisher shown, SmartScreen behavior with protections enabled,
installation, startup, upgrade, and removal. Use a standard account, an
accented path, and a previous IPR version. Preserve preferences, profiles,
source files, recipes, and `.ipr-data` assets. File associations stay
optional. Test opening and exporting offline with the libraries,
configuration, and models bundled in the release.

### Publication

Keep both current promotion gates. Require full CI to pass for the source
`dev` SHA and production CI to pass for the exact `main` SHA. Record the
candidate’s code, assets, notices, and acceptance results. Audit the declared
IPR license (`AGPL-3.0-or-later`), dependency notices, and the provenance of
distributed weights and profiles. Provide a support procedure that includes
the version, OS, and a log the user can review before sharing.
Since December 5, `.sha256` files have LF line endings on every platform.
`sha256sum -c` can verify them directly.

[Windows build](build-windows-standalone.md) ·
[CI and packaging](ci-et-build-multiplateforme.md) ·
[Installer](https://github.com/KimntexX/IPR/issues/33) ·
[Website and updates](https://github.com/KimntexX/IPR/issues/36)

## 8. Milestones and dependencies

### Training the sharpening U-Net

Conventional sharpening performed well and remains the selected approach
for the beta. Training a sharpening-specific U-Net moves into S4. First,
target mild blur and look for visible gains in edges and fine textures at
100% zoom.

1. Prepare sharp and blurred pairs and hold out entire scenes and sessions
   for evaluation. Start with controlled blur and verify results on real
   photos.
2. On the Bayer RAW path, compare a U-Net initialized from denoising
   weights with the same architecture initialized from scratch, using
   the same budget. Keep the shipped denoising weights as a separate
   reference. If the target also covers JPEG and TIFF, evaluate a separate
   RGB U-Net after demosaicing for RAW and on decoded RGB for other formats.
3. Compare each candidate with conventional sharpening on the held-out
   scenes. Check halos, double edges, grain, colors, and synthesized
   texture. Measure interaction with denoising, latency, and memory on
   the reference machine. Use the pilot results to decide how long to train.
4. Present comparison sheets to the project owner. Integrate and qualify
   the model as an option only if the visual gain is confirmed and the
   resource requirements are affordable. Keep conventional sharpening
   available.

[Conventional sharpening](https://github.com/KimntexX/IPR/issues/13)

### Schedule

Durations are **effort estimates for each batch** from its start. Several
batches overlap. Time for capture, signing, and access to test machines
still needs to be scheduled. The order follows P1 to P8 in Section 3.
P1 and P3 belong to S4, P2 belongs to S2, and P4 through P8 make up SI.

| Milestone | Estimated duration | Dependencies and verifiable outcome |
| --- | --- | --- |
| **S0 · Define v1 scope** | 1 week | The 60D and R6 Mark III were confirmed on November 29. Confirm RAW variants, platforms, corpora, and reference machine. Resolve the pending decisions in Section 4. Check the Pi’s network and the Windows signing identity. Freeze the test matrix and per-panel criteria. |
| **S1 · Qualify distribution** | 2–4 weeks | Runs alongside S2 and S3. Test the bilingual site over HTTPS on the Pi, use a test release for the manifest, and validate the signed installer through an actual download. Evaluate the Store channel if required. |
| **S2 · Qualify noise** | 3–6 weeks | After capture and CFA requirements are fixed. Deliver local RAW-folder measurement, independent R6 Mark III and 60D evidence, and profile integration. Qualify the contribution format and test submission and review on the Pi end to end. |
| **S3 · Qualify color** | 4–8 weeks | After obtaining chart photos and held-out scenes. Compute, publish, and qualify IPR profiles for the confirmed scope. Create the color calibration workflow and decide how to handle lens corrections. [Independent camera profiles](references/etude-autonomie-profils-camera.md) |
| **S4 · Validate editing workflows** | 2–4 weeks for acceptance tests | Start with P1 and P3, then repeat acceptance testing after S2 and S3. Qualify migration, history, and export. Test on a clean machine and validate rendering by panel. Evaluate segmentation on fixed, human-reviewed gestures, checking the 85% target by gesture type and checking spill and fine detail. Start the sharpening U-Net pilot when the pairs are ready and estimate the long training run from the pilot. |
| **SI · v1 interface** | 3–5 weeks | After P3. Preferences (P4), English (P5), automatic signed development (P6), message review (P7), and help tips (P8), each reviewed by the project owner. |
| **S5 · Ship the first stable release** | 1–2 weeks | After S1 through S4, SI, and clearance of the Section 4 blockers in the matrix. Verify signing, download, installation, profiles, models, export, the bilingual pages, and voluntary contributions against the exact release artifacts. Obtain owner approval, promote, and publish. |

The critical path runs through capture series and charts, noise and color
profiles, and photographic acceptance testing on the selected cameras
before the final candidate. With corpora available and overlapping
batches, the tentative range is **8–15 weeks**. Installer and site work
can proceed during capture. Assign a `v1.Y.X` version when delivery is
approved. After the first stable release, `Y` tracks feature releases
and `X` tracks fixes.

## 9. Proposed work after the first stable release

- Continue with native Canon decoding, starting with CR3 on the R6 Mark
  III and then CR2 on the 60D, followed by the R5 and 6D Mark II. Qualify
  supported full and compressed RAW modes and verify parity with
  `unpack()`. Keep LibRaw available for other makes. Reassess the
  priority at S0 if a decoding defect prevents validation of a camera in
  scope. [RAW decoder roadmap](roadmap-decodeurs-raw.md)
- Extend segmentation to automatic sky and subject selection (D5,
  assigned to Codex), then to additional families and text guidance
  within B5. Plan heavier refinement and expand the corpus by family
  after evaluating the independent set.
- Extend the initial OS and camera matrix. Qualify additional acceleration,
  IPR lens corrections, advanced display profile management, and HDR
  export variants using separate evidence.
  [ICC display management](gestion-couleurs-affichage.md) ·
  [HDR merge](fusion-hdr.md)
- Add AI denoise for already-rendered JPEG, TIFF, and linear DNG. Use a
  separate RGB model with the same noise-map architecture, weights
  initialized from the RAW model, and an RGB estimator for correlated noise.
- Decide whether to add libjxl to read Lightroom HDR DNG files using
  DNG 1.7 with JPEG XL compression.

For HDR, v1 covers high-contrast, handheld, and moving-subject capture
series (Section 4). External DNG interoperability follows. On November 29,
2026, the project owner decided to start the post-v1 items once higher
priorities are complete. The Masks panel redesign is among them, with
the target design still to be decided.
[HDR follow-up](https://github.com/KimntexX/IPR/issues/40) ·
[Masks panel](https://github.com/KimntexX/IPR/issues/24)

Timing depends on the scope confirmed at S0 and validation of the
released features.

## 10. Division of work — November 29, 2026

Claude and Codex share the Section 3 priorities and Section 4 blockers.
D5 is on hold at this stage. IPR profiles (#39) are pending the project
owner’s decision on the chart. Each batch starts from current `dev` on
the branch shown. Codex measures and qualifies. Claude implements the
engine and interface. Each reviews the other’s work before the owner
reviews the result.

### Phase 1 — initial work in parallel

| Owner | Work | Branch |
| --- | --- | --- |
| Codex | **P1 measurements.** Revalidate OpenCV removal (O6 of #29) for tones, detail, optics, geometry, stacking, and panoramas on 60D and R6 Mark III scenes against `v0.7.122-beta`, the last OpenCV tag. Provide JSON evidence, comparison sheets, and a list of differences. Propose linear and cubic warp references and measure #31. Finish the remaining O5 documentation. | `patch_image_core` |
| Claude | **P1 engine work.** Run ASan and Linux UBSan and address the differences Codex finds. Resolve the `.sha256` LF line endings, verify 60D and R6 Mark III rendering without Lightroom (#39), investigate the `uiPreferencesQmlTests` crash (#25), and update already-shipped items in #28, #32, #38, and #41. | `patch_image_core`, `patch_ci_cd` |
| Claude | **Website `ipr.drive-photo.fr`** (#36 then #35). Add bilingual pages, downloads linked to GitHub Releases, and `updates/latest.json`. | Branch to be created |
| Codex | **Unmerged branches.** Propose how to handle `patch_noise_neural`, `patch_neural_restoration`, `patch_raw_bench`, and `patch_cfa_path_bench` (Section 5). | — |

### Phase 2 — qualification and editor orchestration

| Owner | Work | Branch |
| --- | --- | --- |
| Codex | **P2 qualification.** Protocol and rejection thresholds, R6 Mark III and 60D reproducibility, versioned JSON schemas for the report and contribution (#35), capture guide, and Python-to-C++ parity cases for the estimator. | `patch_noise` |
| Claude | **P2 application.** C++ estimator and shared noise map (bring in `patch_noise` and `patch_noise_algorithm`), in-app assistant, local profile save/import/export/disable, and Qualified or Estimated status. | `patch_noise` |
| Claude | **P3 orchestration.** Move processing from `imageeditor.cpp` into modules. | `patch_editor_sequencer` |
| Codex | **P3 evidence.** Use `iprRenderServer` on the 60D and R6 Mark III corpus to verify pixel-identical rendering and exports before and after the refactor. Cross-review. | `patch_editor_sequencer` |

### Phase 3 — v1 interface

| Owner | Work | Branch |
| --- | --- | --- |
| Claude | **P4** preferences from the project owner’s list. **P5** Qt Linguist integration, translatable text, and tests. **P6** automatic signed development and recipe migration. **P8** help tip component and preference. Apply P7 message changes. | `patch_ui`, `patch_raw_opening` |
| Codex | **P5** English translation of the `.ts` files, manuals, and this roadmap. **P6** signed development regression measurements on the corpus. **P7** inventory of user-facing QML and C++ messages and proposed wording. **P8** button and slider help. | `patch_documentation`, `patch_ui` |

### Blockers requiring captures or project owner review

| Area | Project owner | Codex | Claude |
| --- | --- | --- | --- |
| HDR (#42) | High-contrast, handheld, and moving-subject series on the R6 Mark III and 60D | `iprHdrAudit` and ghosting assessment | Engine fixes |
| Stacking (#23) | 60D series | Audit | Done: disk-full behavior while writing |
| Panorama (#25) | True vertical panorama and a full-frame R6 Mark III series | Audits | Fixes |
| Lenses (#26) | Lightroom export with lens profile, plus a full-frame series | Measure differences | Fixes |
| Noise (#14) | Decide the target | IPR versus Lightroom sheets for both workflows | — |
| AI denoise (#32) | Review the comparison sheets | Sheets for unseen 60D and R6 Mark III scenes | — |
| Retouch (#28) | Review the results | Done: test matrix on both cameras | Done: preview/export differences |
| Foundations (#21) | — | Application preview path parity | Real recipe migration and `.ipr-data` assets |
| Geometry (#22, #30) | Alignment grid and review of suggestions | — | — |
| Installer (#33) | Clean Windows machine (Windows Home lacks Sandbox and Hyper-V) | — | Procedure and test |
