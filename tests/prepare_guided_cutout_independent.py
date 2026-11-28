"""Prepare separate manual reference and gesture catalogs for the locked B5 test."""

import argparse
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

from click_segmentation import sha256, write_json
from prepare_guided_cutout import read_json


def prepare(source, overlay, destination):
    test = {row["id"]: row for row in read_json(overlay)["event_overlay"] if row["role"] == "locked_test"}
    cases = []
    for row in read_json(source)["cases"]:
        if row["id"] not in test:
            continue
        locked = test[row["id"]]
        for field in ("split", "capture_id", "leakage_group"):
            if row[field] != locked[field]:
                raise ValueError(f"Reserved case changed: {row['id']} / {field}")
        if not Path(row["image"]).is_file():
            raise FileNotFoundError(row["image"])
        cases.append(dict(row, manual_only=True))
    if len(cases) != len(test) or len({row["id"] for row in cases}) != len(test):
        raise ValueError("Reserved case selection differs from the locked overlay")
    destination.mkdir(parents=True, exist_ok=False)
    (destination/"aucune-proposition").mkdir()
    catalog = {"schema_version": 1, "cases": cases}
    catalog_path = destination/"catalogue.json"
    write_json(catalog_path, catalog)
    for title, mode, extra in (
        ("1-Tracer-les-gestes", "annotation", ""),
        ("2-Dessiner-les-references", "corpus", ' -ReviewDirectory "%~dp0aucune-proposition"'),
    ):
        script = ('@echo off\n'
                  'powershell.exe -NoProfile -ExecutionPolicy Bypass '
                  '-File "%~dp0..\\..\\tests\\start_segmentation_bench.ps1" '
                  f'-Mode {mode} -Catalog "%~dp0catalogue.json" '
                  f'-OutputDirectory "%~dp0{mode}"{extra} -OpenBrowser\n'
                  'if errorlevel 1 pause\n')
        (destination/f"{title}.cmd").write_text(script, encoding="ascii")
    instructions = """# Lot de validation indépendant

Pour chaque photo, choisis un seul objet visible ou une seule région. Garde le
même objet pour les deux gestes et le masque de référence. Les cheveux, clairs
ou sombres, font partie d'une personne. Si une zone est cachée, trace seulement
la partie visible.

1. Ouvre `1-Tracer-les-gestes.cmd`. Sur chaque photo essayée, sauvegarde deux
   objets distincts nommés `Objet - trace` et `Objet - peinture`, en remplaçant
   Objet par un nom qui te permettra de retrouver le même sujet. Fais le premier
   avec un contour fermé d'un geste ordinaire. Fais le second au pinceau, comme
   dans IPR. Garde les erreurs naturelles de ces gestes. Coche « Contour
   complet vérifié » pour chaque geste, puis sauvegarde-le.
2. Ouvre `2-Dessiner-les-references.cmd` dans un second temps. Crée un masque
   précis manuellement sur le même objet et nomme-le exactement `Objet`, sans
   le suffixe du geste. Laisse le fond à l'extérieur. Si une bordure est
   réellement indécidable, marque-la en incertain. Renseigne l'étendue de la
   zone, puis utilise le statut Relu et coche la vérification humaine avant
   la sauvegarde définitive.
3. Travaille d'abord les scènes variées et les découpes délicates que tu vois
   dans le lot. Un détail fin, une frontière à faible contraste et une ombre
   portante sont utiles pour mesurer des erreurs différentes. Garde les gestes
   tels qu'ils étaient au premier passage.

L'application d'annotation ouvre les photos localement. Le lot et ses masques
sont réservés à la mesure après gel du modèle. Les annotations restent dans
les dossiers `annotation` et `corpus` de ce kit.
"""
    (destination/"LIRE.md").write_text(instructions, encoding="utf-8")
    return {"schema_version": 1, "created_utc": datetime.now(timezone.utc).isoformat(),
            "source_catalog_sha256": sha256(source), "locked_overlay_sha256": sha256(overlay),
            "prepared_catalog_sha256": sha256(catalog_path), "case_count": len(cases),
            "session_count": len({row["leakage_group"] for row in cases}),
            "cameras": dict(Counter(row["camera"] for row in cases)), "case_ids": [row["id"] for row in cases],
            "image_pixels_opened": False, "manual_reference_proposals": 0, "model_evaluations": 0}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "overlay", "destination", "result"):
        parser.add_argument(key, type=Path)
    options = parser.parse_args()
    if options.result.exists():
        raise FileExistsError(options.result)
    write_json(options.result, prepare(options.source, options.overlay, options.destination))
