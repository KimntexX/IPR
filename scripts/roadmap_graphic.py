"""Draw the stable roadmap (docs/architecture/roadmap-stable.md) as one SVG per language.

The points live in ROWS, with their GitHub issue: move one when its stage changes, then run
`python scripts/roadmap_graphic.py`. Both languages are written from the same rows.
"""

from html import escape
from pathlib import Path

OUTPUT = Path(__file__).resolve().parents[1] / "docs" / "architecture" / "diagrams"
DATE = {"fr": "27 décembre 2026", "en": "27 December 2026"}

TEXT = {
    "fr": {
        "title": "Feuille de route d'IPR",
        "subtitle": "État au {date}. Une version majeure par marque d'appareils ; les versions v1.Y améliorent et stabilisent.",
        "columns": [("Avant la v1", "Bloquants : essais et prises de l'utilisateur"),
                    ("v1.Y · améliorer et stabiliser", "Ce qui existe déjà, à parfaire"),
                    ("v1.Y · nouvelles fonctions", "Ensuite, une fois le reste stable")],
        "none": "Aucun bloquant",
        "brands": "Versions majeures : une marque à la fois",
        "brands_note": "Ordre proposé, à confirmer : il dépend des boîtiers et des RAW disponibles. Chaque marque demande : "
                       "décodage, loi de bruit, profils de couleur, optique et validation photographique.",
    },
    "en": {
        "title": "IPR roadmap",
        "subtitle": "Status on {date}. One major version per camera brand; v1.Y versions improve and stabilise.",
        "columns": [("Before v1", "Blockers: the user's checks and shots"),
                    ("v1.Y · improve and stabilise", "What already exists, to be perfected"),
                    ("v1.Y · new features", "Next, once the rest is stable")],
        "none": "No blocker",
        "brands": "Major versions: one brand at a time",
        "brands_note": "Proposed order, to be confirmed: it depends on the cameras and raw files available. Each brand needs: "
                       "decoding, noise law, colour profiles, lens corrections and photographic validation.",
    },
}

# (domain, before v1, improve, new), each point as (French, English, issues).
ROWS = [
    (("Couleur, tons et détail", "Colour, tone and detail"),
     [("Séance de bruit indépendante", "Independent noise session", "#34"),
      ("Fin de la revalidation des rendus", "End of the render revalidation", "#29 #31")],
     [("Température, exposition et contraste aux extrêmes", "Temperature, exposure and contrast extremes", "#10 #11 #12"),
      ("Netteté : réglage Détail", "Sharpening: Detail control", "#13"),
      ("Débruitage : modèle réentraîné", "Noise reduction: retrained model", "#14 #32"),
      ("Profils mesurés sur mire, noir des DCP", "Profiles measured on a chart, DCP black", "#39 #38")],
     [("Tons automatiques, préréglages, rendus créatifs", "Auto tone, presets, creative looks", "#46 #50 #51"),
      ("Vecteurscope", "Vectorscope", "#47"),
      ("Débruitage des JPEG et TIFF, super-résolution", "JPEG and TIFF denoising, super-resolution", "#54 #55"),
      ("U-Net de netteté, priorité faible", "Sharpening U-Net, low priority", "#92")]),
    (("Masques et détourage", "Masks and cutout"),
     [],
     [("Notre propre modèle de détourage, à la place de SAM 2.1", "Our own cutout model, in place of SAM 2.1", "#41"),
      ("Contours et détails fins de l'objet au clic", "Edges and fine details of the clicked object", "#43"),
      ("Panneau, vitesse avec 16 masques", "Panel, speed with 16 masks", "#24")],
     [("Ciel, sujet et personnes automatiques", "Automatic sky, subject and people", "#41 #52"),
      ("Masques de profondeur, flou d'objectif", "Depth masks, lens blur", "#53")]),
    (("Retouche", "Retouching"),
     [("Revue d'une ligne, d'un contour fin et d'une grande zone", "Review of a line, a fine edge and a large area", "#28")],
     [("Grandes reconstructions", "Large reconstructions", "#28 #43")],
     [("Poussières répétées, éléments gênants", "Repeated dust spots, distractions", "#56"),
      ("Reconstruction générative", "Generative reconstruction", "#57")]),
    (("Géométrie et objectifs", "Geometry and lenses"),
     [("Sigma 70-200 : photo nette jusque dans les coins", "Sigma 70-200: a photo sharp into the corners", "#26")],
     [("Redressement des façades et intérieurs", "Straightening façades and interiors", "#30 #22"),
      ("Profil intégré au RAW, multiplicateurs", "Profile embedded in the raw, teleconverters", "#45 #78"),
      ("Vitesse des déformations", "Speed of the warps", "#31")],
     [("Correction d'objectif manuelle, franges", "Manual lens correction, defringing", "#48"),
      ("Guides de perspective à la main", "Hand-drawn perspective guides", "#49")]),
    (("Assembler", "Merging"),
     [("Rafale du 60D", "60D burst", "#23"),
      ("Panorama vertical, série du R6 Mark III", "Vertical panorama, R6 Mark III series", "#25")],
     [("HDR : fort contraste, main levée, sujet mobile", "HDR: high contrast, handheld, moving subject", "#42 #40"),
      ("Empilement : turbulence, sujet mobile", "Stacking: turbulence, moving subject", "#23"),
      ("Panorama : sol, végétation, parallaxe", "Panorama: ground, foliage, parallax", "#25")],
     [("Empilement qui gagne en définition", "Stacking that gains definition", "#76"),
      ("Bords de panorama inventés par un réseau", "Panorama edges filled by a network", "#27")]),
    (("Fichiers, export et partage", "Files, export and sharing"),
     [],
     [("DNG vérifié dans Photoshop et DxO", "DNG checked in Photoshop and DxO", "#9"),
      ("Dossiers synchronisés et réseau", "Synced and network folders", "#80"),
      ("Notes et libellés XMP", "XMP ratings and labels", "#79")],
     [("WebDAV, OneDrive, Dropbox, Google Drive, Lightroom", "WebDAV, OneDrive, Dropbox, Google Drive, Lightroom", "#81–#87"),
      ("Préréglages d'export, ICC, HDR, autres formats", "Export presets, ICC, HDR, more formats", "#66–#70"),
      ("Impression, diaporama, galeries, prise de vue reliée", "Printing, slideshow, galleries, tethering", "#71–#74")]),
    (("Photothèque", "Photo library"),
     [],
     [("Priorité 1 : dérush rapide, navigation et notes pendant le développement",
       "Priority 1: fast culling, navigate and rate during a development", "#91")],
     [("Bibliothèque, import vérifié, collections", "Library, verified import, collections", "#58 #59 #61"),
      ("Mots-clés, carte, personnes", "Keywords, map, people", "#60 #62 #63"),
      ("Comparaison, copies virtuelles, mobile", "Comparison, virtual copies, mobile", "#64 #65 #75")]),
    (("Application et installation", "Application and setup"),
     [("Windows : mise à niveau, désinstallation, compte standard", "Windows: upgrade, uninstall, standard account", "#33"),
      ("Linux : essai sur trois vrais bureaux", "Linux: test on three real desktops", "#88"),
      ("Contrôle de l'anglais", "Review of the English texts", "#37")],
     [("Signature Windows et Apple, essai sur un Mac", "Windows and Apple signing, test on a Mac", "#33 #20"),
      ("Mises à jour et envoi d'une qualification", "Updates and sending a qualification", "#36 #35"),
      ("IA sous Linux et macOS, sans GPU", "AI on Linux and macOS, without a GPU", "#32"),
      ("Cadenceur : sortir les 36 réglages", "Sequencer: move the 36 adjustments out", "#77 #21")],
     []),
]

# One major version per brand; the order after Canon is a proposal.
BRANDS = [
    ("v1", "Canon", ("EOS 60D et R6 Mark III ; 2000D, 6D Mark II et R5 en v1.Y", "EOS 60D and R6 Mark III; 2000D, 6D Mark II and R5 in v1.Y")),
    ("v2", "Sony", ("ARW, matrice Bayer", "ARW, Bayer sensor")),
    ("v3", "Nikon", ("NEF, dont la compression HE", "NEF, including HE compression")),
    ("v4", "Fujifilm", ("RAF, dématriçage X-Trans à écrire", "RAF, X-Trans demosaicing to write")),
    ("v5 +", ("Autres", "Others"), ("Panasonic, OM System, Pentax… une version chacun", "Panasonic, OM System, Pentax… one version each")),
]

# Ink, grid and the one accent: the reader's eye goes from the blockers to the major versions.
INK, SECOND, GRID, SURFACE, BAND = "#191919", "#5c5c5c", "#d9dde2", "#ffffff", "#f5f7f9"
COLUMN = ["#c2410c", "#1f6bc4", "#5b6675"]  # each also named by its column header
WIDTH, MARGIN, DOMAIN, GAP, SIZE = 1600, 32, 190, 14, 15


def wrap(text, width, size=SIZE):
    """Lines of at most `width` pixels, from the average width of a Segoe UI or Arial letter."""
    limit, lines = int(width / (size * 0.52)), [""]
    for word in text.split():
        candidate = f"{lines[-1]} {word}".strip()
        if len(candidate) > limit and lines[-1]:
            lines.append(word)
        else:
            lines[-1] = candidate
    return lines


def draw(language):
    index, text = ("fr", "en").index(language), TEXT[language]
    parts = []
    column_width = (WIDTH - 2 * MARGIN - DOMAIN - 3 * GAP) / 3

    def put(x, y, content, size=SIZE, fill=INK, weight="normal"):
        parts.append(f'<text x="{x:g}" y="{y:g}" font-size="{size}" fill="{fill}" font-weight="{weight}">{escape(content)}</text>')

    def box(x, y, width, height, fill, radius=8, stroke="none"):
        parts.append(f'<rect x="{x:g}" y="{y:g}" width="{width:g}" height="{height:g}" rx="{radius}" fill="{fill}" stroke="{stroke}"/>')

    put(MARGIN, 50, text["title"], 30, weight="bold")
    put(MARGIN, 80, text["subtitle"].format(date=DATE[language]), 17, SECOND)

    top = 106
    columns = [MARGIN + DOMAIN + GAP + i * (column_width + GAP) for i in range(3)]
    for x, color, (name, note) in zip(columns, COLUMN, text["columns"]):
        box(x, top, column_width, 4, color, 2)
        put(x, top + 28, name, 18, weight="bold")
        put(x, top + 49, note, 14, SECOND)

    y = top + 66
    for row, (domain, *cells) in enumerate(ROWS):
        laid = []
        for points in cells:
            lines = []
            for point in points:
                label = wrap(point[index], column_width - 34)
                # The issue numbers follow the text, on its last line when they fit.
                issues = point[2]
                if len(label[-1]) + len(issues) + 2 > int((column_width - 34) / (SIZE * 0.52)):
                    label.append("")
                lines.append((label, issues))
            laid.append(lines)
        height = max(sum(len(label) * 20 + 7 for label, _ in lines) for lines in laid) + 19
        height = max(height, 46)
        if row % 2 == 0:
            box(MARGIN - 12, y, WIDTH - 2 * MARGIN + 24, height, BAND)
        for number, line in enumerate(wrap(domain[index], DOMAIN, 16)):
            put(MARGIN, y + 28 + number * 20, line, 16, weight="bold")
        for number, (x, color, lines) in enumerate(zip(columns, COLUMN, laid)):
            if not lines and number == 0:
                put(x + 18, y + 28, text["none"], SIZE, SECOND)
            baseline = y + 28
            for label, issues in lines:
                parts.append(f'<circle cx="{x + 5:g}" cy="{baseline - 5:g}" r="4" fill="{color}"/>')
                for count, line in enumerate(label):
                    last = count == len(label) - 1
                    tail = f'<tspan fill="{SECOND}" font-size="13">{"  " if line else ""}{escape(issues)}</tspan>' if last else ""
                    parts.append(f'<text x="{x + 18:g}" y="{baseline:g}" font-size="{SIZE}" fill="{INK}" xml:space="preserve">{escape(line)}{tail}</text>')
                    baseline += 20
                baseline += 7
        y += height

    y += 34
    put(MARGIN, y, text["brands"], 20, weight="bold")
    y += 18
    width = (WIDTH - 2 * MARGIN - 4 * GAP) / 5
    for number, (version, brand, note) in enumerate(BRANDS):
        x = MARGIN + number * (width + GAP)
        firm = number == 0
        parts.append(f'<rect x="{x:g}" y="{y:g}" width="{width:g}" height="104" rx="10" fill="{"#e8f1fc" if firm else SURFACE}" '
                     f'stroke="{COLUMN[1] if firm else "#9aa4b0"}" stroke-width="1.5"{"" if firm else " stroke-dasharray=\"6 4\""}/>')
        name = brand if isinstance(brand, str) else brand[index]
        put(x + 16, y + 33, f"{version} · {name}", 19, weight="bold")
        for count, line in enumerate(wrap(note[index], width - 32, 14)):
            put(x + 16, y + 57 + count * 18, line, 14, SECOND)
    y += 104 + 28
    for line in wrap(text["brands_note"], WIDTH - 2 * MARGIN, 14):
        put(MARGIN, y, line, 14, SECOND)
        y += 19
    height = y + 10

    summary = text["subtitle"].format(date=DATE[language])
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{WIDTH}" height="{height:g}" viewBox="0 0 {WIDTH} {height:g}" '
            f'role="img" aria-labelledby="title desc" font-family="Segoe UI,Arial,sans-serif">\n'
            f'<title id="title">{escape(text["title"])}</title>\n<desc id="desc">{escape(summary)}</desc>\n'
            f'<rect width="{WIDTH}" height="{height:g}" fill="{SURFACE}"/>\n' + "\n".join(parts) + "\n</svg>\n")


def main():
    for language, name in (("fr", "roadmap-stable.svg"), ("en", "roadmap-stable_en.svg")):
        (OUTPUT / name).write_text(draw(language), encoding="utf-8", newline="\n")
        print(OUTPUT / name)


if __name__ == "__main__":
    main()
