"""Qualification of continuity beyond the local contour band."""

import argparse
from datetime import datetime, timezone
from pathlib import Path
import random
from statistics import median
from time import monotonic

import numpy as np
from PIL import Image, ImageEnhance
import psutil
import torch

from click_segmentation import boundary, sha256, write_json
from evaluate_guided_cutout_confirmation import load_cases
from export_guided_cutout_user_guides import collect
from guided_cutout_cnn import GuidedCutout
from guided_cutout_completion import (NATIVE_TILE, REACH, SCALE, complete, completion_loss, connected_growth, cut,
                                      native_refine, probabilities, training_sample)
from prepare_guided_cutout import read_json
from study_guided_cutout_cnn import dilate, raster, read_object, tensor


def examples(rgb, labels, rng, how_many, radii, ellipse=False):
    truth = labels == 255
    sides = np.argwhere(boundary(truth[::4, ::4]))
    half = NATIVE_TILE//2
    for index in range(how_many):
        radius = radii[index % len(radii)]
        for _ in range(96):
            if not len(sides) or min(truth.shape) < NATIVE_TILE:
                break
            center = sides[rng.randrange(len(sides))]*4 + 2
            y, x = np.clip(center-half, 0, np.asarray(truth.shape)-NATIVE_TILE)
            if not (80 <= center[0]-y < NATIVE_TILE-80 and 80 <= center[1]-x < NATIVE_TILE-80):
                continue
            region = np.s_[y:y+NATIVE_TILE, x:x+NATIVE_TILE]
            local = truth[region]
            known = labels[region]
            if min(local.sum(), (known == 0).sum()) < 2400:
                continue
            aspect = rng.uniform(.58, 1.16) if ellipse else 1
            angle = rng.uniform(0, 2*np.pi) if ellipse else 0
            guide = cut(local, center - [y,x], radius, aspect, angle)
            if guide.sum() < 1024 or ((local & ~guide) & ~dilate(guide, 24)).sum() < 128:
                continue
            yield rgb[region], known, guide, [int(x),int(y)], radius
            break


def real_examples(rgb, labels, guide, rng, count):
    missed = (labels[::4,::4] == 255) & ~guide[::4,::4]
    near = guide[::4,::4]
    missed &= dilate(near, REACH//SCALE) & ~dilate(near, 6)
    locations = np.argwhere(missed)
    if not len(locations) or min(guide.shape) < NATIVE_TILE:
        return
    used = []
    for _ in range(count * 12):
        point = locations[rng.randrange(len(locations))] * 4
        y,x = np.clip(point-NATIVE_TILE//2,0,np.asarray(guide.shape)-NATIVE_TILE)
        if any(max(abs(y-yy),abs(x-xx)) < 96 for yy,xx in used):
            continue
        region = np.s_[y:y+NATIVE_TILE,x:x+NATIVE_TILE]
        if guide[region].sum() < 1024 or (labels[region] == 0).sum() < 1024:
            continue
        used.append((y,x))
        yield training_sample(rgb[region],labels[region],guide[region])
        if len(used) >= count:
            return


def stage(model, probe, rgb, guide, device, threshold, budget):
    coarse = complete(probabilities(model, rgb, guide, device, budget), guide, threshold)
    polished = native_refine(probe, rgb, coarse)
    # Only the boundary of the recovered region can change in the fine pass.
    scoped = dilate(coarse & ~guide, 12)
    merged = connected_growth(guide, np.where(scoped, polished, coarse) & dilate(guide, REACH))
    return coarse, merged


def score(prediction, guide, labels, far):
    foreground, background = labels == 255, labels == 0
    added = prediction & ~guide
    missing = foreground & ~guide
    return {"true_added": int((added & foreground).sum()), "false_added": int((added & background).sum()),
            "removed_original": int((guide & ~prediction).sum()),
            "missing_pixels": int(missing.sum()), "far_missing": int(far.sum()),
            "far_recovered": int((added & far).sum())}


def diagnostic(plan, assets, model, probe, device, budget):
    size = (6959, 4639)
    raw = np.memmap(plan["diagnostic"]["rgb"], dtype=np.uint8, mode="r", shape=(*size,3))
    guide = np.memmap(plan["diagnostic"]["guide"], dtype=np.bool_, mode="r", shape=size)
    ipr = np.memmap(plan["diagnostic"]["ipr"], dtype=np.bool_, mode="r", shape=size)
    x0,y0,x1,y1 = plan["diagnostic"]["crop"]
    region = np.s_[y0:y1,x0:x1]
    color = np.asarray(raw[region])
    seed = np.asarray(guide[region])
    coarse, merged = stage(model,probe,color,seed,device,plan["threshold"],budget)
    vx0,vy0,vx1,vy1 = plan["diagnostic"]["view"]
    view = np.s_[vy0-y0:vy1-y0,vx0-x0:vx1-x0]
    before = ImageEnhance.Brightness(Image.fromarray(color[view])).enhance(1.65)
    gray = before.convert("L").convert("RGB")
    cards = []
    facts = {}
    for name,label,mask in (("source", "Photo éclaircie", np.ones(seed.shape,bool)),
                             ("guide", "Tracé enregistré", seed),
                             ("ipr", "Affinage IPR", ipr[region]),
                             ("coarse", "Extension par le contexte", coarse),
                             ("fine", "Extension puis affinement", merged)):
        preview = Image.composite(before, gray, Image.fromarray(mask[view]).convert("L"))
        preview.thumbnail((1100,800))
        preview.save(assets/f"{name}.jpg", quality=94)
        cards.append(f'<figure><figcaption>{label}</figcaption><img src="{name}.jpg"></figure>')
        if name != "source":
            added = mask[view] & ~seed[view]
            facts[name] = {"new_pixels": int(added.sum()),
                           "new_pixels_beyond_24": int((added & ~dilate(seed,24)[view]).sum())}
    (assets/"index.html").write_text(
        '<!doctype html><meta charset="utf-8"><title>6V1A9539 · Continuité du masque</title>'
        '<style>body{font:16px system-ui;background:#212830;color:#eee;margin:24px}'
        'main{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:20px}'
        'figure{margin:0}img{width:100%}</style><h1>6V1A9539</h1>'
        '<p>Diagnostic qualitatif sur le tracé enregistré. La correction d’aberration chromatique '
        'est désactivée sur ce rendu de référence, et la photo est exclue de l’apprentissage.</p><main>'
        + "".join(cards) + "</main>", encoding="utf-8")
    return facts


def run(path, result):
    if result.exists():
        raise FileExistsError(result)
    plan = read_json(path)
    for filename, digest in plan["hashes"].items():
        if sha256(filename) != digest:
            raise ValueError(f"Frozen input changed: {filename}")
    cases = load_cases(read_json(Path(plan["confirmation"])))
    targets = {row["object_id"]:row for row in cases if row["guide"] == "trace"}
    train = [r for r in read_json(Path(plan["training"]))["records"]
             if r["split"] == "train" and r["guide"] == "trace" and r["leakage_group"] not in plan["held"]]
    for key in ("capture_id", "source_sha256", "leakage_group"):
        if {r[key] for r in train} & {r[key] for r in targets.values()}:
            raise ValueError(f"Training overlaps confirmation in {key}")
    if any("6V1A9539" in Path(row["image"]).stem.upper() for row in train):
        raise ValueError("Diagnostic photo found in training")
    rng = random.Random(plan["seed"])
    torch.manual_seed(plan["seed"])
    torch.set_num_threads(2)
    torch.backends.cudnn.allow_tf32 = False
    torch.backends.cuda.matmul.allow_tf32 = False
    torch.use_deterministic_algorithms(True)
    device = torch.device("cuda")
    model = GuidedCutout().to(device)
    if "initial_checkpoint" in plan:
        checkpoint = plan["initial_checkpoint"]
        if checkpoint not in plan["hashes"]:
            raise ValueError("Initial checkpoint fingerprint missing")
        model.load_state_dict(torch.load(checkpoint,map_location="cpu",weights_only=True)["model"])
    opt = torch.optim.AdamW(model.parameters(), lr=0.0008)
    assets = Path(plan["assets"])
    assets.mkdir(parents=True, exist_ok=False)
    process = psutil.Process()
    start = monotonic()

    def budget():
        if psutil.virtual_memory().percent >= 92 or process.memory_info().rss > 4*1024**3:
            raise MemoryError("Completion exceeds the RAM budget")
        if torch.cuda.memory_allocated() > 4*1024**3 or monotonic()-start > plan["max_seconds"]:
            raise RuntimeError("Completion exceeds its GPU memory or time budget")

    pools = {}
    trained = []
    for row in train:
        budget()
        rgb, labels = read_object([row])
        count = 0
        for index,(color,target,guide,_,_) in enumerate(examples(
                rgb, labels, rng, plan["crops_per_object"], plan["train_radii"], ellipse=True)):
            if index % 4 == 3:
                guide = target == 255
            features, label = training_sample(color, target, guide)
            allowed = dilate(features[1], REACH//SCALE)
            pools.setdefault(row["capture_id"], []).append((tensor(features, "cpu"), label, allowed))
            count += 1
        trained.append({"object_id": row["object_id"], "image":Path(row["image"]).name,
                        "capture_id":row["capture_id"], "truth_sha256":row["truth_sha256"], "crops":count})
    del rgb, labels
    real_pool = {}
    real_training = []
    if "real_training" in plan:
        setup_path = plan["real_training"]
        if setup_path not in plan["hashes"]:
            raise ValueError("Actual gestural input fingerprint missing")
        setup = read_json(Path(setup_path))
        actual, missing = collect(setup,Path(setup["annotations"]),"train")
        if missing or len(actual) != setup["expected_gestures"]:
            raise ValueError("Actual gesture input incomplete")
        actual = [r for r in actual if r["leakage_group"] not in plan["held"]]
        for key in ("capture_id","source_sha256","leakage_group"):
            if {r[key] for r in actual} & {r[key] for r in targets.values()}:
                raise ValueError(f"Actual training overlaps test in {key}")
        for row in actual:
            budget()
            rgb, labels = read_object([row])
            guide_mask = raster(row)
            count = 0
            for features, target in real_examples(rgb,labels,guide_mask,rng,plan["real_crops_per_gesture"]):
                valid = dilate(features[1],REACH//SCALE)
                real_pool.setdefault(row["capture_id"],[]).append((tensor(features,"cpu"), target, valid))
                count += 1
            real_training.append({"object_id":row["object_id"],"image":Path(row["image"]).name,
                                  "guide":row["guide"],"truth_sha256":row["truth_sha256"],
                                  "gesture_mask_sha256":row["gesture_mask_sha256"],"crops":count})
            del rgb,labels,guide_mask
        if len(real_pool) < plan["batch"]//2:
            raise ValueError("Too few actual capture groups")
    print(f"{sum(map(len,pools.values()))} crops across {len(pools)} training captures", flush=True)
    if real_pool:
        print(f"{sum(map(len,real_pool.values()))} actual guide crops across {len(real_pool)} captures", flush=True)
    if len(pools) < plan["batch"]:
        raise ValueError("Insufficient distinct capture groups")
    losses = []
    for step in range(plan["steps"]):
        budget()
        real_count = plan["batch"]//2 if real_pool else 0
        rows = [rng.choice(pools[key]) for key in rng.sample(sorted(pools),plan["batch"]-real_count)]
        rows.extend(rng.choice(real_pool[key]) for key in rng.sample(sorted(real_pool),real_count))
        features = torch.stack([row[0] for row in rows]).to(device)
        labels, allowed = [torch.from_numpy(np.stack([row[i] for row in rows]))[:,None].to(device) for i in (1,2)]
        opt.zero_grad(set_to_none=True)
        loss = completion_loss(model(features), labels, features[:,3:4].bool(), allowed)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(),1,error_if_nonfinite=True)
        opt.step()
        losses.append(float(loss.detach()))
        if (step+1) % 128 == 0:
            print(f"{step+1}/{plan['steps']} loss={sum(losses[-128:])/128:.4f}", flush=True)
    checkpoint = assets/"completion.pt"
    torch.save({"model": model.state_dict(), "steps":plan["steps"]}, checkpoint)
    model.eval()
    del pools,real_pool
    probe = Path(plan["probe"]).resolve()
    diag = diagnostic(plan, assets, model, probe, device, budget)
    print("Diagnostic board ready", flush=True)
    records = []
    coverage = []
    validate = random.Random(plan["validation_seed"])
    for target in targets.values():
        budget()
        color, labels = read_object([target])
        crops = list(examples(color, labels, validate, len(plan["test_radii"]), plan["test_radii"]))
        coverage.append({"image":Path(target["image"]).name,"valid_crops":len(crops),
                         "requested_crops":len(plan["test_radii"])})
        for rgb, truth, guide, origin, radius in crops:
            budget()
            clean = truth == 255
            far = clean & ~dilate(guide,24)
            ipr = native_refine(probe,rgb,guide)
            coarse, fine = stage(model,probe,rgb,guide,device,plan["threshold"],budget)
            clean_test = complete(probabilities(model,rgb,clean,device,budget),clean,plan["threshold"])
            records.append({"image":Path(target["image"]).name, "category":target["category"],
                            "crop_origin_xy":origin,"radius_px":radius,"truth_sha256":target["truth_sha256"],
                            "ipr":score(ipr,guide,truth,far), "coarse":score(coarse,guide,truth,far),
                            "fine":score(fine,guide,truth,far),
                            "false_additions_on_clean_guide":int((clean_test & (truth == 0)).sum())})
        print("Validation", Path(target["image"]).name, flush=True)
    if len(records) < plan["min_valid_crops"] or sum(row["valid_crops"] > 0 for row in coverage) < 6:
        raise ValueError(f"Not enough valid controlled omissions: {coverage}")
    sums = {}
    for arm in ("ipr","coarse","fine"):
        counts = {key: sum(row[arm][key] for row in records) for key in records[0][arm]}
        counts["far_recovery_median"] = median(row[arm]["far_recovered"]/row[arm]["far_missing"] for row in records)
        counts["addition_precision"] = counts["true_added"]/max(1,counts["true_added"]+counts["false_added"])
        sums[arm] = counts
    clean_median = median(row["false_additions_on_clean_guide"] for row in records)
    criterion = plan["criteria"]
    fine = sums["fine"]
    passed = (fine["far_recovery_median"] >= criterion["median_far_recovery"]
              and fine["addition_precision"] >= criterion["addition_precision"]
              and clean_median <= criterion["max_median_false_added_on_clean"]
              and fine["removed_original"] == 0)
    write_json(result, {"schema_version":1,"created_utc":datetime.now(timezone.utc).isoformat(),
                        "plan_sha256":sha256(path),"checkpoint_sha256":sha256(checkpoint),
                        "training":trained, "real_training":real_training,
                        "losses":losses,"records":records,"summary":sums,
                        "validation_coverage":coverage, "numerical_gate_passed":passed,
                        "clean_median_false_added":clean_median,
                        "diagnostic_9539":diag,"photo_9539_scored":False,"seconds":monotonic()-start,
                        "peak_ram_bytes":getattr(process.memory_info(),"peak_wset",None),
                        "peak_cuda_bytes":torch.cuda.max_memory_allocated()})


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("plan",type=Path)
    cli.add_argument("result",type=Path)
    args=cli.parse_args()
    run(args.plan,args.result)
