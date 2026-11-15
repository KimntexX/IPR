"""Local manual B5 annotation server. No models, downloads or outbound requests."""
from __future__ import annotations

import argparse
import datetime
from http.server import BaseHTTPRequestHandler, HTTPServer
import io
import json
from pathlib import Path
import re
import secrets
import uuid
from urllib.parse import parse_qs, urlparse

import numpy as np
from PIL import Image, ImageDraw

from click_segmentation import read_rgb, sha256, write_json

UI = Path(__file__).parent / "annotation_ui"
MAX_BODY = 2_000_000


def rasterize(size, entries):
    width, height = size
    if width < 1 or height < 1 or width*height > 40_000_000:
        raise ValueError("Image hors du budget de 40 millions de pixels")
    if not isinstance(entries, list) or len(entries) > 2000:
        raise ValueError("Trop de gestes")
    mask = Image.new("L", size, 0)
    draw = ImageDraw.Draw(mask)
    clicks, labels = [], []
    total_points = 0
    for entry in entries:
        if not isinstance(entry, dict):
            raise ValueError("Geste invalide")
        kind, points = entry.get("kind"), entry.get("points")
        if kind not in {"brush", "polygon", "click"} or not isinstance(points, list) or not points:
            raise ValueError("Geste invalide")
        total_points += len(points)
        if total_points > 30_000:
            raise ValueError("Trop de points")
        normalized = np.asarray(points, dtype=np.float64)
        if normalized.shape != (len(points), 2) or not np.isfinite(normalized).all() or np.any(normalized < 0) or np.any(normalized >= 1):
            raise ValueError("Coordonnées hors de l'image")
        if kind == "click":
            if len(points) != 1 or entry.get("label") not in (0, 1):
                raise ValueError("Clic invalide")
            clicks.append(points[0]); labels.append(entry["label"])
            continue
        label = entry.get("label")
        if label not in (0, 128, 255):
            raise ValueError("Étiquette de masque invalide")
        pixels = [tuple(p) for p in normalized * [width, height]]
        if kind == "polygon":
            if len(pixels) < 3:
                raise ValueError("Un contour demande trois points au minimum")
            draw.polygon(pixels, fill=label)
        else:
            radius = entry.get("radius")
            if not isinstance(radius, (float, int)) or not np.isfinite(radius) or not .00005 <= radius <= .1:
                raise ValueError("Rayon de pinceau invalide")
            radius *= max(size)
            draw.line(pixels, fill=label, width=max(1, round(2*radius)), joint="curve")
            for x, y in pixels:
                draw.ellipse((x-radius, y-radius, x+radius, y+radius), fill=label)
    return mask, clicks, labels


class Store:
    def __init__(self, catalog, output):
        self.catalog_path, self.output = Path(catalog).resolve(), Path(output).resolve()
        data = json.loads(self.catalog_path.read_text(encoding="utf-8"))
        self.cases = {}
        for case in data["cases"]:
            if case["id"] in self.cases:
                raise ValueError("Identifiant de photo dupliqué")
            case = dict(case)
            case["image"] = str((self.catalog_path.parent / case["image"]).resolve())
            if Path(case["image"]).suffix.lower() not in {".jpg", ".jpeg", ".png"}:
                raise ValueError("L'annotation attend une image rendue JPEG ou PNG")
            self.cases[case["id"]] = case
        self.output.mkdir(parents=True, exist_ok=True)
        snapshot = dict(data)
        snapshot["cases"] = list(self.cases.values())
        snapshot["origin_catalog_sha256"] = sha256(self.catalog_path)
        durable_catalog = self.output / ("catalog-" + snapshot["origin_catalog_sha256"][:16] + ".json")
        if durable_catalog.exists():
            if json.loads(durable_catalog.read_text(encoding="utf-8")) != snapshot:
                raise ValueError("La copie conservée du catalogue a changé")
        else:
            write_json(durable_catalog, snapshot)

    def describe(self):
        return [{k: v for k, v in c.items() if k != "image"} | {"file": Path(c["image"]).name}
                for c in self.cases.values()]

    def source_size(self, case):
        with Image.open(case["image"]) as source:
            if source.width*source.height > 40_000_000:
                raise ValueError("Image hors du budget d'annotation de 40 Mpx")
            hint = case.get("source_hint")
            exif = source.getexif()
            if hint and (exif.get(272) != hint.get("camera")
                         or exif.get_ifd(34665).get(36867) != hint.get("taken")):
                raise ValueError("Les métadonnées de la photo ont changé : régénérez le catalogue")
            return source.size[::-1] if exif.get(274, 1) in {5, 6, 7, 8} else source.size

    def image(self, case_id):
        case = self.cases[case_id]
        size = self.source_size(case)
        if size[0]*size[1] > 16_000_000:
            import psutil
            if psutil.virtual_memory().available < 2*1024**3:
                raise ValueError("Libérez 2 Gio de RAM avant d'ouvrir cette photo dans l'annotateur")
        rgb, info = read_rgb(case["image"], max_side=100_000)
        with io.BytesIO() as stream:
            Image.fromarray(rgb).save(stream, format="PNG", compress_level=1)
            encoded = stream.getvalue()
        return encoded, info, sha256(case["image"])

    def revisions(self, case_id):
        found = {}
        for path in self.output.glob("*/annotation.json"):
            row = json.loads(path.read_text(encoding="utf-8"))
            if row["case_id"] != case_id:
                continue
            key = row["object_id"]
            if key not in found or row["revision"] > found[key]["revision"]:
                found[key] = row
        return list(found.values())

    def save(self, payload):
        case = self.cases[payload["case_id"]]
        size = self.source_size(case)
        source_hash = sha256(case["image"])
        if payload.get("source_sha256") != source_hash:
            raise ValueError("La photo a changé : rechargez-la avant de sauvegarder")
        object_id = payload.get("object_id") or uuid.uuid4().hex
        if not isinstance(object_id, str) or not re.fullmatch("[a-f0-9]{32}", object_id):
            raise ValueError("Identifiant d'objet invalide")
        revision = 1
        for path in self.output.glob("*/annotation.json"):
            previous = json.loads(path.read_text(encoding="utf-8"))
            if previous["object_id"] == object_id and previous["case_id"] != case["id"]:
                raise ValueError("Cet objet appartient à une autre photo")
            if previous["object_id"] == object_id:
                revision = max(revision, previous["revision"] + 1)
        for row in self.revisions(case["id"]):
            if row["object_id"] == object_id and row["source_sha256"] != source_hash:
                raise ValueError("L'objet appartient à une autre version de la photo")
        mask, points, labels = rasterize(size, payload["entries"])
        completed = payload.get("completed") is True
        name = str(payload.get("name", "")).strip()[:200]
        difficulty = str(payload.get("difficulty", "non-classee"))[:100]
        if completed:
            if not name or 1 not in labels or mask.getextrema()[1] != 255:
                raise ValueError("Nommez l'objet, tracez son masque et ajoutez au moins un clic positif")
            for point, label in zip(points, labels):
                pixel = mask.getpixel((int(point[0]*size[0]), int(point[1]*size[1])))
                if pixel != (255 if label else 0):
                    raise ValueError("Un clic ne correspond pas au masque : positif dans l'objet, négatif dans le fond")
        now = datetime.datetime.now(datetime.timezone.utc).isoformat()
        counts = mask.histogram()
        record = {"schema_version": 1, "created_utc": now, "case_id": case["id"],
            "object_id": object_id, "revision": revision, "name": name, "difficulty": difficulty,
            "session": case.get("session"), "camera": case.get("camera"),
            "split": case.get("split", "unassigned"), "source_sha256": source_hash,
            "oriented_size": list(size), "entries": payload["entries"],
            "points": points, "labels": labels, "completed": completed,
            "mask_pixels": {"background": counts[0], "uncertain": counts[128], "foreground": counts[255]},
            "origin": "manual; this tool supplies no model prediction",
            "independent_review": False, "tool_sha256": sha256(__file__),
            "ui_sha256": {name: sha256(UI/name) for name in ("index.html", "app.js", "style.css")}}
        # Write new immutable revisions. The JSON is the commit marker, written last.
        directory = self.output / uuid.uuid4().hex
        directory.mkdir(exist_ok=False)
        with (directory/"mask.png").open("xb") as stream:
            mask.save(stream, format="PNG")
        record["truth"] = str(directory/"mask.png")
        record["truth_sha256"] = sha256(directory/"mask.png")
        write_json(directory/"annotation.json", record)
        return record

    def export(self, split="development"):
        if split not in {"development", "reserve"}:
            raise ValueError("Choisissez développement ou réserve")
        cases = []
        for case_id, case in self.cases.items():
            for row in self.revisions(case_id):
                if not row["completed"] or row["split"] != split:
                    continue
                if sha256(case["image"]) != row["source_sha256"] or sha256(row["truth"]) != row["truth_sha256"]:
                    raise ValueError("Une source ou un masque annoté a changé")
                cases.append({"id": row["object_id"], "image": case["image"], "truth": row["truth"],
                    "points": row["points"], "labels": row["labels"], "session": row["session"],
                    "camera": row["camera"], "split": row["split"], "difficulty": row["difficulty"],
                    "diagnostic_target": row["name"]})
        if not cases:
            raise ValueError("Aucun objet terminé à exporter")
        stamp = datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
        path = self.output/f"manifest-{split}-v001-{stamp}.json"
        write_json(path, {"campaign": "b5-manual-annotations", "data_version": "v001",
            "threads": 8, "max_side": 1024, "subset": split, "catalog_sha256": sha256(self.catalog_path), "cases": cases})
        return path


def server_for(store, port=0):
    token = secrets.token_urlsafe(32)

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def send(self, body, kind="application/json", code=200, headers=None):
            self.send_response(code)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Content-Security-Policy", "default-src 'self'; img-src 'self' blob:; style-src 'self'; connect-src 'self'; frame-ancestors 'none'")
            for name, value in (headers or {}).items():
                self.send_header(name, value)
            self.end_headers(); self.wfile.write(body)

        def json(self, value, code=200):
            self.send(json.dumps(value, ensure_ascii=False).encode(), code=code)

        def authorized(self):
            origin = self.headers.get("Origin")
            allowed = f"http://127.0.0.1:{self.server.server_port}"
            return (secrets.compare_digest(self.headers.get("X-IPR-Token", ""), token)
                    and origin in {None, allowed})

        def do_GET(self):
            parsed = urlparse(self.path)
            static = {"/": ("index.html", "text/html; charset=utf-8"),
                      "/app.js": ("app.js", "text/javascript; charset=utf-8"),
                      "/style.css": ("style.css", "text/css; charset=utf-8")}
            if parsed.path in static:
                name, kind = static[parsed.path]
                return self.send((UI/name).read_bytes(), kind)
            if not self.authorized():
                return self.json({"error": "Accès local non autorisé"}, 403)
            try:
                if parsed.path == "/api/catalog":
                    return self.json({"cases": store.describe(), "output": str(store.output)})
                case_id = parse_qs(parsed.query).get("id", [""])[0]
                if parsed.path == "/api/revisions":
                    return self.json(store.revisions(case_id))
                if parsed.path == "/api/image":
                    encoded, _, digest = store.image(case_id)
                    return self.send(encoded, "image/png", headers={"X-IPR-Source-Sha256": digest})
                self.json({"error": "Chemin inconnu"}, 404)
            except (KeyError, ValueError, OSError) as error:
                self.json({"error": str(error)}, 400)

        def do_POST(self):
            if not self.authorized() or self.headers.get("Content-Type") != "application/json":
                return self.json({"error": "Accès local non autorisé"}, 403)
            try:
                length = int(self.headers.get("Content-Length", "0"))
                if not 0 < length <= MAX_BODY:
                    raise ValueError("Requête trop grande ou vide")
                self.connection.settimeout(10)
                payload = json.loads(self.rfile.read(length))
                if self.path == "/api/save":
                    return self.json(store.save(payload))
                if self.path == "/api/export":
                    return self.json({"path": str(store.export(payload.get("split", "development")))})
                self.json({"error": "Chemin inconnu"}, 404)
            except (ValueError, KeyError, TypeError, OSError) as error:
                self.json({"error": str(error)}, 400)

    server = HTTPServer(("127.0.0.1", port), Handler)
    return server, token


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--port", type=int, default=0)
    parser.add_argument("--ready-file", type=Path)
    args = parser.parse_args()
    store = Store(args.catalog, args.output)
    server, token = server_for(store, args.port)
    import os
    url = f"http://127.0.0.1:{server.server_port}/#token={token}"
    try:
        if args.ready_file:
            write_json(args.ready_file, {"url": url, "pid": os.getpid(), "output": str(store.output)})
        print(url, flush=True)
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
