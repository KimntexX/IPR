<!-- translation-source: docs/INDEX.md; sha256: 48270444927d63bd9b65c5c9614317c879da92ffe3939dc4af08b95522e203b0 -->
*[Français](INDEX.md) | [English](INDEX_en.md)*

# IPR Documentation Index

This file is the single entry point for versioned documentation. It distinguishes between documentation that defines the product, evidence that validates it, and logs that explain its evolution.

| Domain | Role | Entry Point |
| --- | --- | --- |
| Architecture | Durable structure, contracts, and diagrams | [architecture/README.md](architecture/README.md) |
| Specifications | Expected behavior, independent of any work session | [specifications/README.md](specifications/README.md) |
| Decisions | Stable architectural choices and their consequences | [decisions/README.md](decisions/README.md) |
| Validation | Protocols, status matrix, and reproducible measurements | [validation/README.md](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/validation/README.md) |
| Reports | Session logs and dated histories | [reports/README.md](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/reports/README.md) |
| User | Getting started, adjustment families and shortcuts | [user/README_en.md](user/README_en.md) |
| Technical | LaTeX reference manual and compilable sources | [technical/latex/README.md](technical/latex/README.md) |
| Scholar | Courses on models used by IPR | [scholar/README.md](scholar/README.md) |

## Governance Rules

Document formatting: [common LaTeX conventions](AGENTS.md).

Background courses: [digital image architecture — PDF](scholar/cours-11-architecture-images.pdf)
and [associated practical work](scholar/README.md#cours-11--architecture-des-images).

Practical guide: [testing features autonomously](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/validation/procedure-tests-autonomes.md).

Tracking: [CSV and curves](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/validation/metrics/README.md),
[prioritized backlog](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/reports/sessions/session-2026-10-08.md).

1. A session report records dated facts; it does not become a specification through accumulation.
2. A completed feature updates its specification, the validation matrix, and if necessary, an ADR.
3. Raw measurement files remain immutable and are separated from their conclusions.
4. A decision that impacts compatibility, rendering, or data format receives a numbered ADR.
5. Markdown/LaTeX sources are versioned. Outputs in `build/`, caches, and synchronized files are generated locally and ignored by Git. Scholar PDFs are the exception: they are produced at the root of `scholar/` for direct consultation.

## Migration Completed

Historical content, previously grouped in `docs/rapport/`, was distributed on October 3, 2026 into appropriate responsibility areas. This old folder was then deleted. The registry preserves the source-destination correspondence: [reports/migration-registry.md](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/reports/migration-registry.md).
