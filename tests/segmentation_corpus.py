"""Inventory rendered local photos without decoding RAW or assigning a test reserve."""
import argparse
import datetime
from pathlib import Path

from PIL import Image

from click_segmentation import write_json


def metadata(path, alias, root):
    with Image.open(path) as image:
        exif = image.getexif()
        details = exif.get_ifd(34665)
        camera = exif.get(272)
        taken = details.get(36867)
        session = None
        if camera and taken:
            try:
                date = datetime.datetime.strptime(taken, "%Y:%m:%d %H:%M:%S").date()
                # Conservative grouping across folders; never separate variants of one day.
                session = f"{camera}|{date.isoformat()}"
            except (ValueError, TypeError):
                pass
        return {"root": alias, "relative_path": path.relative_to(root).as_posix(),
                "size_bytes": path.stat().st_size, "width": image.width, "height": image.height,
                "camera": camera, "taken": taken, "session": session,
                "annotation_status": "missing", "split": "exploratory" if session else "unassigned"}


def collect(roots, per_root=2):
    records, errors, selected, seen_sessions = [], [], [], set()
    for alias, root in roots:
        root = Path(root).resolve()
        count = 0
        for path in sorted(root.rglob("*")):
            if not path.is_file() or path.suffix.lower() not in {".jpg", ".jpeg"}:
                continue
            try:
                row = metadata(path, alias, root)
                records.append(row)
                if row["session"] and row["session"] not in seen_sessions and count < per_root:
                    seen_sessions.add(row["session"])
                    selected.append({"id": f"{alias}-{count+1}", "image": str(path.resolve()),
                        "camera": row["camera"], "session": row["session"], "split": "exploratory",
                        "points": [[.5, .5]], "labels": [1], "difficulty": "unannotated"})
                    count += 1
            except (OSError, ValueError) as error:
                errors.append({"root": alias, "file": path.relative_to(root).as_posix(), "error": str(error)})
    return {"schema_version": 1, "created_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
            "scope": "JPEG metadata only; sorted traversal, no quality selection; no RAW eligibility inferred",
            "session_policy": "EXIF camera + capture day, merged across roots; no mtime fallback",
            "selection_policy": "First two distinct known sessions per root, diagnostic only, no test reserve",
            "records": records, "errors": errors}, {"threads": 8, "max_side": 1024, "cases": selected}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", action="append", required=True, help="alias=directory")
    parser.add_argument("--inventory", type=Path, required=True)
    parser.add_argument("--manifest", type=Path, required=True)
    args = parser.parse_args()
    roots = [entry.split("=", 1) for entry in args.root]
    inventory, manifest = collect(roots)
    write_json(args.inventory, inventory)
    write_json(args.manifest, manifest)


if __name__ == "__main__":
    main()
