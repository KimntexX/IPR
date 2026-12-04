"""Compare two native-size stack methods against the frozen best constituent."""

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
from time import perf_counter

import numpy as np

from analysis.render import RenderServer
from stack_detail_from_audit import inspect, project
from stack_detail_audit import sha256


def load(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def verify(current, definition, prior):
    for data, method in ((current, "current"), (definition, "bayer-drizzle-1x")):
        if not (data["stack_method"] == method and data["sources_intact"]
                and data["end_to_end_stack_timing"] and data["dng_round_trip"]["reopened"]):
            raise ValueError(f"{method}: rendering, timing or DNG verification failed")
    for key in ("candidate_revision", "sources_sha256", "frames", "common_area", "frame_size", "used_frames"):
        if current[key] != definition[key]:
            raise ValueError(f"The two stacks disagree on {key}")
    prior_digests = [state["sha256"] for state in prior["singles"]]
    if current["sources_sha256"] != prior_digests:
        raise ValueError("The fixed references belong to another series")


def peak_working_set(process):
    if os.name != "nt":
        return None
    import ctypes
    from ctypes import wintypes

    class Counters(ctypes.Structure):
        _fields_ = [("size", wintypes.DWORD), ("faults", wintypes.DWORD)] + [
            (name, ctypes.c_size_t) for name in
            ("peak", "current", "peak_paged", "paged", "peak_nonpaged", "nonpaged", "pagefile", "peak_pagefile")
        ]

    counters = Counters()
    counters.size = ctypes.sizeof(counters)
    if not ctypes.windll.psapi.GetProcessMemoryInfo(ctypes.c_void_p(int(process._handle)),
                                                  ctypes.byref(counters), counters.size):
        return None
    return counters.peak / 1e9


def measure(current_path, definition_path, previous_path, folder, executable, regions=None):
    current, definition, prior = map(load, (current_path, definition_path, previous_path))
    verify(current, definition, prior)
    spec = load(regions) if regions is not None else prior["region_spec"]
    edge = np.asarray(spec["edge"], dtype=np.float64)
    x, y, w, h = spec["flat"]
    flat = np.array([[x, y], [x + w, y], [x, y + h], [x + w, y + h]])
    single = prior["best_single"]
    frame = next(f for f in current["frames"] if f["source"] == single and f["used"])
    transform = np.asarray(frame["reference_to_frame"]).reshape(3, 3)
    origin = np.asarray(current["common_area"][:2])
    if regions is None:
        delta = np.asarray(prior["stack_metadata"]["common_area"][:2]) - origin
        edge += delta
        flat += delta
    best_path = folder / single
    expected = current["sources_sha256"][current["frames"].index(frame)]
    if sha256(best_path) != expected:
        raise ValueError("The best view differs from the original RAW")
    signed_optics = dict(lens_correction=True, chromatic_aberration=True, signed_development=True)
    with RenderServer(executable) as single_server:
        start = perf_counter()
        single_server.working_rgb(best_path, (0, 0, 1, 1), **signed_optics)
        single_resources = dict(seconds_decode_to_first_pixel=perf_counter() - start,
                                peak_working_set_gb=peak_working_set(single_server.process))
    methods = {}
    best_flat = project(flat + origin, transform)
    if "single_flat" in spec:
        x, y, w, h = spec["single_flat"]
        best_flat = np.array([[x, y], [x + w, y], [x, y + h], [x + w, y + h]])
    with RenderServer(executable) as server:
        best = inspect(server, best_path, project(edge + origin, transform),
                       best_flat, signed_optics, search=spec.get("single_edge_search_px", 8))
        for path, data in ((current_path, current), (definition_path, definition)):
            image = path.parent / "stack.dng"
            measured = inspect(server, image, edge, flat, {})
            methods[data["stack_method"]] = dict(**measured,
                seconds_decode_registration_and_merge=data["seconds_stack_from_decoded"],
                peak_working_set_gb=data["peak_memory_gb_after_stack"], scratch_gb=data["scratch_gb"],
                band_rows=data["band_rows"], bayer_blend=data["bayer_blend"],
                dng_round_trip=data["dng_round_trip"], dng_sha256=sha256(image),
                audit_worktree_dirty=data["candidate_dirty"],
                stack_audit_sha256=sha256(path), rejected_share=data["rejected_share"])
    return dict(region_spec=spec, used_frames=current["used_frames"], common_area=current["common_area"],
                source_revision=current["candidate_revision"], source_hashes=current["sources_sha256"],
                render_server_sha256=server.sha256, best_single=dict(file=single, sha256=expected, **single_resources, **best),
                stacks=methods)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("current", "definition", "previous", "sources", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--server", required=True, type=Path)
    parser.add_argument("--regions", type=Path,
                        help="Same physical regions relocated on the current stack, in its pixel coordinates")
    args = parser.parse_args()
    result = measure(args.current, args.definition, args.previous, args.sources, args.server, args.regions)
    proof = dict(schema_version=1, data_version=1, campaign_id=args.output.stem,
                 measured_at_utc=datetime.now(timezone.utc).isoformat(),
                 methodology="The fixed edge and flat patch of the first campaign, evaluated at native sampling "
                             "on both reopened DNGs and the frozen best RAW in signed development. "
                             "Job time includes decode, registration and merge, and excludes DNG writing and reopening. "
                             "Memory is the Windows process peak working set sampled after the job.",
                 **result)
    with args.output.open("x", encoding="utf-8") as stream:
        json.dump(proof, stream, indent=2, allow_nan=False)
        stream.write("\n")


if __name__ == "__main__":
    main()
