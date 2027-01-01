"""Move consecutive guide crossings with a shared displacement cost."""

import numpy as np


OFFSETS = np.arange(-24, 25, 2)
ANCHOR = 4
NEIGHBOURS = ((-1, -1), (-1, 0), (-1, 1), (0, -1), (0, 1), (1, -1), (1, 0), (1, 1))


def contour_tracks(guide):
    """Track one crossing per scanline where the guide boundary is locally single-valued."""
    ys, left = np.nonzero(guide[:, 1:] != guide[:, :-1])
    xs = left + 1
    previous, active = {}, {}
    track = []
    current_y = -1
    for i, (y, x) in enumerate(zip(ys, xs)):
        if y != current_y:
            previous, active = (active if y == current_y + 1 else {}), {}
            current_y = y
        polarity = bool(guide[y, x])
        if i and ys[i - 1] == y and xs[i - 1] + 2 >= x:
            continue
        reach = min(x - ANCHOR, guide.shape[1] - x - ANCHOR, 2 * int(OFFSETS[-1]) + 4)
        if i and ys[i - 1] == y:
            reach = min(reach, (x - xs[i - 1] - 4) // 2)
        if i + 1 < xs.size and ys[i + 1] == y:
            reach = min(reach, (xs[i + 1] - x - 4) // 2)
        if reach < 2:
            continue
        neighbours = [previous[(x+dx, polarity)] for dx in (0, -1, 1)
                      if (x+dx, polarity) in previous]
        tail = neighbours[0] if len(neighbours) == 1 else None
        if tail is None or track[tail][-1][0] == y:
            tail = len(track)
            track.append([])
        track[tail].append((y, x, reach))
        active[x, polarity] = tail
    return [np.asarray(t) for t in track if len(t) >= 12]


def crossing_features(rgb, guide, track):
    y, x, reach = track.T
    direction = np.where(guide[y, x], 1, -1)
    c = x[:, None] + OFFSETS
    valid = np.abs(OFFSETS) <= reach[:, None]

    def read(columns):
        return rgb[y[:, None], columns.clip(0, rgb.shape[1] - 1)].astype(np.float32) / 255

    def magnitude(a):
        return np.sqrt(np.mean(a * a, axis=-1))

    left = sum(read(c - step) for step in (1, 2, 3, 4)) / 4
    right = sum(read(c + step) for step in (0, 1, 2, 3)) / 4
    outer_left = read(c - 8)
    outer_right = read(c + 7)
    seed_left = read(x[:, None] - reach[:, None])
    seed_right = read(x[:, None] + reach[:, None] - 1)
    short, wide = magnitude(right-left), magnitude(outer_right-outer_left)
    within = magnitude(left-outer_left) + magnitude(right-outer_right)
    seed_error = magnitude(left-seed_left) + magnitude(right-seed_right)
    seed_swap = magnitude(left-seed_right) + magnitude(right-seed_left)
    shifts = np.broadcast_to(OFFSETS / OFFSETS[-1], c.shape)
    return np.stack((short, wide, within, seed_error, seed_swap-seed_error,
                     np.abs(shifts), shifts * direction[:, None]), axis=-1), valid


def training_rows(rgb, guide, labels):
    for color, mask, truth in ((rgb, guide, labels), (rgb.swapaxes(0,1), guide.T, labels.T)):
        for track in contour_tracks(mask):
            rows = track[::8]
            y, x, _ = rows.T
            features, valid = crossing_features(color, mask, rows)
            sample = x[:, None] + OFFSETS
            nearby = [truth[y[:, None], (sample+d).clip(0, mask.shape[1]-1)] for d in (-2,-1,0,1)]
            known = np.logical_and.reduce([value != 128 for value in nearby]) & valid
            left, right = nearby[0], nearby[-1]
            positive = known & (left != right) & ((right == 255) == mask[y, x, None])
            for f, allowed, edge in zip(features, known, positive):
                if edge.any():
                    # Several equally valid reference crossings remain positive.
                    false = allowed & ~edge
                    if false.any():
                        yield f[edge].mean(axis=0) - f[false].mean(axis=0)


def fit_weights(groups):
    """Fit an L2-regularized pairwise ranking on equally weighted gestures."""
    matrix = np.concatenate(groups).astype(np.float64)
    weights = np.concatenate([np.full(len(g), 1 / (len(groups) * len(g))) for g in groups])
    scale = np.maximum(np.sqrt((weights[:, None] * matrix**2).sum(axis=0)), 0.02)
    matrix /= scale
    beta = np.zeros(matrix.shape[1])
    ridge = np.eye(beta.size) * 0.18
    for _ in range(12):
        p = 1 / (1 + np.exp(np.clip(matrix @ beta, -50, 50)))
        curvature = weights * p * (1-p)
        gradient = ridge @ beta - matrix.T @ (weights*p)
        beta -= np.linalg.solve(ridge + matrix.T @ (curvature[:, None]*matrix), gradient)
    return beta / scale


def coherent_offsets(scores, allowed):
    distance = np.abs(OFFSETS[:, None] - OFFSETS[None, :])
    transition = np.where(distance <= 4, -0.12*distance, -np.inf)
    total = np.where(allowed[0], scores[0], -np.inf)
    parent = np.empty(scores.shape, np.int8)
    for row in range(1, len(scores)):
        paths = total[:, None] + transition
        parent[row] = paths.argmax(axis=0)
        total = np.where(allowed[row], scores[row] + paths.max(axis=0), -np.inf)
    best = np.empty(len(scores), np.int8)
    best[-1] = total.argmax()
    for row in range(len(scores)-1, 0, -1):
        best[row-1] = parent[row, best[row]]
    return OFFSETS[best]


def axis_proposals(rgb, guide, weights, output):
    for track in contour_tracks(guide):
        sample = np.unique(np.r_[0:len(track):4, len(track)-1])
        features, allowed = crossing_features(rgb, guide, track[sample])
        scores = features @ weights
        # Anchor both ends so that a missing track does not create a seam.
        allowed[[0,-1]] &= OFFSETS == 0
        chosen = coherent_offsets(scores, allowed)
        shift = np.clip(np.rint(np.interp(np.arange(len(track)), sample, chosen)).astype(np.int32),
                        -track[:, 2], track[:, 2])
        for index in np.flatnonzero(shift):
            y, x, _ = track[index]
            delta = shift[index]
            sl = np.s_[y, min(x,x+delta):max(x,x+delta)]
            # 1 marks additions and 2 removals. Conflicts leave the guide unchanged.
            addition = bool(guide[y, x]) == (delta < 0)
            output[sl] |= 1 if addition else 2


def simple_points_table():
    def components(points, connectivity, touch):
        count = 0
        while points:
            found = {points.pop()}
            queue = list(found)
            while queue:
                a, b = queue.pop()
                more = {(y, x) for y, x in points if max(abs(y-a),abs(x-b)) <= 1
                        and (connectivity == 8 or abs(y-a)+abs(x-b) == 1)}
                points -= more
                found |= more
                queue.extend(more)
            count += bool(found & touch)
        return count

    near = set(NEIGHBOURS)
    sides = {(y,x) for y,x in near if y == 0 or x == 0}
    result = []
    for value in range(256):
        fg = {point for i, point in enumerate(NEIGHBOURS) if value & (1 << i)}
        result.append(components(fg.copy(), 4, sides) == 1 and components(near - fg, 8, near) == 1)
    return np.array(result)


SIMPLE = simple_points_table()


def transport(guide, changes):
    """Only accept simple points, for both the foreground and its complement."""
    result = np.pad(guide, 1)
    yy, xx = np.nonzero((changes != 0) & (changes != 3))
    goal = changes[yy, xx] == 1
    phases = (yy % 3) * 3 + xx % 3
    yy, xx = yy + 1, xx + 1
    for _ in range(int(OFFSETS[-1])):
        moved = 0
        for phase in range(9):
            index = (phases == phase) & (result[yy, xx] != goal)
            y, x = yy[index], xx[index]
            code = np.zeros(len(y), np.uint8)
            for i, (dy, dx) in enumerate(NEIGHBOURS):
                code |= result[y+dy, x+dx].astype(np.uint8) << i
            safe = SIMPLE[code]
            result[y[safe], x[safe]] = goal[index][safe]
            moved += int(safe.sum())
        if not moved:
            break
    return result[1:-1, 1:-1]


def propose(rgb, guide, weights):
    changes = np.zeros(guide.shape, np.uint8)
    axis_proposals(rgb, guide, weights, changes)
    axis_proposals(rgb.swapaxes(0, 1), guide.T, weights, changes.T)
    return transport(guide, changes)
