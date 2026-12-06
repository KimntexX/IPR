<!-- translation-source: docs/validation/protocols/README.md; sha256: be08b812b21e0677d6e2b516a4e99e86adc6598e6081dfed112d690e24d3b21d -->
*[Français](README.md) | [English](README_en.md)*

# Validation Protocols

October 10, 2026 consolidation: **one evolving protocol per group**, with a [common base](protocole-commun.md). A campaign produces a new versioned/timestamped JSON memory, not a dated protocol per cursor.

Start with the [autonomous procedure](../procedure-tests-autonomes.md), the [generator](../tools/generateur-images-tests.md), and the [matrix](../matrice-validation.md). **Ready protocol ≠ validated feature**: old Standard validations are not automatically transferred to the Camera Neutral pipeline.

## Current Catalog

**Photos to take for v1.** The [list by priority](prises-de-vues-v1.md) links to the protocol for each series.

Cross-cutting measurements: [opening and browsing performance](protocole-performance-ouverture.md).

Specialized RAW capture: [color charts and camera characterization](protocole-mires-couleur.md)
covers equipment, lighting, captures and reference data. The campaign remains pending.

| Group | Maintained Protocol | Coverage / Limits |
| --- | --- | --- |
| Detection | [Lines and click-based segmentation](protocole-detection.md) | Straightening, guided cutout and click-based object selection. Qualification limits are in the matrix. |
| RAW / profiles / base | [RAW and Profiles](protocole-raw-profils.md) | Base, DCP, WB, normalization, restoration; neutral/auto-WB generation only |
| Lights | [Lights](protocole-lumieres.md) | EV, contrast, shadows, blacks, HL, whites |
| Curves | [Curves](protocole-courbes.md) | Luminance and R/G/B; native analyzer/JSON, complementary ramps/HDR |
| Color | [Color](protocole-couleur.md) | Temperature, tint, vibrance, saturation, grays; native analyzer/JSON |
| Mixer | [Mixer](protocole-melangeur.md) | Eight H/S/L bands, extremes, and intermediates |
| Point Color | [Point Color](protocole-couleur-point.md) | Presets based on Lightroom models. Campaign and study pending. |
| Color grading | [Grading](protocole-grading.md) | Native analyzer/JSON; circularity and complementary transitions |
| Effects | [Effects](protocole-effets.md) | Texture, clarity, veiling, grain, blur; native/JSON ROIs |
| Noise | [Noise](protocole-bruit.md) | Luminance/chrominance, activation, Haar ROI; separate AI |
| Sharpening | [Sharpening](protocole-nettete.md) | Native analyzer/JSON; edge profiles and complementary coupling |
| Stacking | [Stacking](protocole-empilement.md) | Tripod and handheld bursts, moving subjects, the Moon and stars |
| HDR merge | [HDR merge](protocole-hdr.md) | Tripod, handheld and moving-subject sequences for the R6 Mark III and 60D |
| Panorama | [Panorama](protocole-panorama.md) | Horizontal and vertical series for both cameras, parallax and edges |
| Optics | [Optics](protocole-optique.md) | Independent lens and fringing corrections, tests with and without corrections, and specialized geometry and fringing checks |
| UI / persistence / export | [Cross-functional recipe](protocole-ihm-persistance-export.md) | Getting started, sidecars, INI, zoom, single-image and batch export, and DNG reading in third-party software |

All photographic groups from the generator are covered. The [matrix](../matrice-validation.md)
tracks separate qualification and limits for geometry, masks, retouching and AI.

## Mergers and Specialized Methods

- Temperature + Tint + Vibrance + Saturation → Color, with gray levels.
- Texture + Clarity + Veiling → Effects, with Grain/Blur.
- Mixer extremes + intermediates → Mixer.
- Initial noise + v2 → Noise.

The eleven old files become stable references. Historical JSONs and verdicts remain unchanged; old wording remains in Git history.

Separately maintain the [Canon Whites diagnostic](protocole-blancs-canon.md), attached to RAW, distinct from Kelvin and the Whites cursor.
The [v1 base protocol](protocole-base-colorimetrique-v1.md) preserves charter, color charts, and bibliography; its UI/export context is historical.

## Memory and Maintenance

Follow the [JSON contract](../data/README.md) and the common protocol.
The user removes image exports manually after analysis. Preserve RAW files and
JSON evidence. Keep one report per feature group. CSV files and plots are derived.

Create a group from the [template](../../templates/validation-protocol-template.md). Use the [unified analyzers](../tools/analyseurs-groupes.md) for new campaigns. Old modes/probes remain historical; specialized recipes not covered by common metrics are reported.
