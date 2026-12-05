# Analyse des corrections optiques

Rapport évolutif des corrections d'objectif (distorsion, vignettage, aberration chromatique latérale).
Protocole : [protocole-optique.md](../protocols/protocole-optique.md). Suivi :
[#26](https://github.com/KimntexX/IPR/issues/26) (profils LCP) et
[#45](https://github.com/KimntexX/IPR/issues/45) (profil écrit par le boîtier).

## 3 décembre 2026 — Agrandissement des profils Adobe (`AutoScale`)

**Constat.** Une correction de distorsion en coussinet ramène les bords vers le centre. Lightroom agrandit alors l'image jusqu'à remplir
les coins, sauf si le profil le refuse. IPR n'agrandissait jamais et répétait les derniers pixels, d'où des traînées au bord.

**Réglage du profil.** Les fichiers LCP d'Adobe portent `stCamera:AutoScale`. Sur les 3 633 profils installés sur le poste de mesure,
3 577 ne l'ont pas, 52 valent « False » et 4 « True ». Le RF 24-105 F2.8 L IS USM Z a deux fichiers aux 294 entrées et coefficients
identiques. Le premier dit « False », le second, « v2 », dit « True ».

**Règle retenue.** IPR agrandit l'image jusqu'à ce que chaque pixel du cadre ait une source, sauf si `AutoScale` vaut « False ».
Une correction en barillet ne demande aucun agrandissement. Entre deux versions d'un même profil, la recherche automatique prend
la plus récente. Une photo déjà enregistrée avec une version plus ancienne passe elle aussi à la plus récente, sur décision de
l'utilisateur du 3 décembre : à l'ouverture avec un message dans le panneau RAW, au préchargement, à l'export par lot et quand une étape
de l'historique est restaurée. Un profil dont le fichier a changé est signalé, jamais remplacé.

### Sigma 70-200 F2.8 DG OS HSM S018 à 200 mm, R6 Mark III

Profil sans `AutoScale`. La photo `6V1A0001` montre la Lune sur fond noir : elle donne **un seul point**, à 32 % du chemin vers le coin.

| Déplacement de la Lune quand le profil est activé | |
| --- | ---: |
| Lightroom | +2,037 % |
| IPR avant | −0,241 % |
| IPR après | +1,960 % |

Les coefficients seuls donnent −0,242 %, et +2,046 % avec l'agrandissement qui remplit les coins (×1,0229). Sans profil,
les deux logiciels coïncident à 0,5 px près. Avec, l'écart passe de 30 px à moins de 1 px.

### RF 24-105 F2.8 L IS USM Z, R6 Mark III

Écart radial d'IPR par rapport à l'export Lightroom « Paramètres de l'appareil », médiane par bande, du centre vers les coins.

| Photo | Version | 15–35 % | 35–55 % | 55–75 % | 75–100 % |
| --- | --- | ---: | ---: | ---: | ---: |
| `6V1A9539`, 105 mm | avant | −2,58 % | −2,19 % | −2,02 % | −2,45 % |
| | après | +1,11 % | +1,55 % | +1,73 % | +1,27 % |
| `6V1A0032`, 24 mm | avant et après | −0,24 % | −0,15 % | −0,05 % | −0,06 % |

À 105 mm, les traînées au bord disparaissent. L'écart restant vient du profil écrit par le boîtier, que Lightroom utilise par défaut
et qu'IPR ne lit pas encore (#45). Avec le premier profil Adobe choisi à la main, Lightroom n'agrandit pas, et IPR non plus.

### Limites et suites

- La distorsion du Sigma à 200 mm n'est vérifiée qu'en un point. Une photo détaillée jusque dans les coins reste à comparer.
- « True » n'a pas été mesuré dans Lightroom : IPR le traite comme l'absence du réglage.
- Le cadrage des photos déjà retouchées change quand leur profil demande l'agrandissement, masques et retouches locales compris.
  La version du moteur de rendu change, et le panneau RAW le signale.
- Le panorama multiplie la focale en pixels par cet agrandissement.

[Mesures](../raw/lens-autoscale-v001-20261203T174018Z.json)

## 3 décembre 2026 — Profil embarqué « Paramètres de l'appareil » (#45)

### Ce que contient le CR3

Les **14 CR3** plein format du R6 Mark III avec le RF 24-105 mm F2.8 L IS
USM Z dans `tests/image/base` ont un enregistrement **CTMD type 14**. La
référence lit son contenu de 328 octets, en mots non signés de 16 bits
petit-boutistes. Elle retrouve les mêmes valeurs qu'ExifTool 13.64 sur chaque
fichier. Le R7 avec le Sigma dans ce dossier ne fournit pas cet
enregistrement. [Table publique Canon d'ExifTool](https://exiftool.org/TagNames/Canon.html#LensCorrectionInfo) ·
[Documentation de la contribution ExifTool](https://github.com/exiftool/exiftool/commit/cbf7b81)

| Champ du contenu type 14 | Octet de départ | Interprétation retenue |
| --- | ---: | --- |
| `LensCorrectionPoints` | 0 | 17 points dans ce corpus, lecteur borné de 15 à 17 |
| `PeripheralIlluminationCurve` | 6 | Transmission relative échantillonnée |
| `LensCorrectionPositions` | 54 | Positions croissantes des nœuds, origine zéro implicite |
| `LensCorrectionCurve1/2/3` | 98, 144, 236 | Courbes conservées en entier, avec 16 384 comme unité de référence |

Les interrupteurs d'éclairage périphérique, de distorsion et
d'aberration se lisent séparément dans les MakerNotes. Ils attestent
des réglages du boîtier. Leur présence ne décrit pas l'association des
trois courbes à une transformation ou à un canal. Les blocs publics
`LensCorrectionData1–4` du type 9 sont mentionnés pour d'autres
modèles ; leur rôle n'est pas établi pour cette correction.
[Manuel Canon du R6 Mark III](https://cam.start.canon/en/C022/manual/html/UG-04_Shooting_0360.html)

### Vignettage

Sur les **13 blocs XMP `Camera Settings`** associés à ces RAW, les nœuds
de vignettage sont reproduits par
`r_i = position_i / (188,22625 × focale EXIF en mm)` et
`T_i = illumination_i / 8191`. À 24 mm sur `6V1A0032`, le dernier
nœud donne `r = 1,0056603` et une transmission de `0,108778`.
L'erreur absolue est inférieure à **5 × 10⁻⁷** sur les deux coordonnées
de tous les nœuds comparés, à la précision décimale du XMP.
La constante radiale est une calibration empirique de ce couple
boîtier–objectif en plein format. Le début et la fin de la courbe
ne définissent pas à eux seuls le repère du capteur après recadrage.

Une transmission positive correspond à un gain physique `1/T` en
linéaire. La mesure identifie les nœuds publiés dans le XMP. Elle laisse
ouvertes la convention exacte d'interpolation, le traitement des
valeurs proches de zéro, et l'ordre du gain dans le développement.
Dans la spécification DNG, `FixVignetteRadial` décrit explicitement
un gain et `WarpRectilinear` une transformation inverse, éventuellement
par canal. Ces opcodes fournissent une convention d'implémentation
publique. La relation entre leurs coefficients et les courbes Canon
reste à établir. [Spécification DNG 1.7.1, chapitre 7](https://helpx.adobe.com/content/dam/help/en/photoshop/pdf/DNG_Spec_1_7_1_0.pdf)

### Distorsion, échelle et aberration

La géométrie du XMP exporté par Lightroom a été comparée aux pixels
des TIFF 16 bits à corrections désactivées et activées. Les paires ont
les mêmes dimensions, la même balance et le même profil Camera Neutral.
Le rayon de netteté déclaré diffère mais la netteté vaut zéro des deux
côtés. L'aberration latérale est sur zéro. À 105 mm, le sidecar de la
photo sélectionne aujourd'hui le LCP Adobe. Le TIFF `objectif/6V1A9539.tif`
déclare bien `Camera Settings` et `LensProfileIsEmbedded=True`. C'est
le TIFF qui fait foi pour le rendu de cette paire.

Pour le repère principal des images, le modèle d'épreuve
`r_source ≈ s × r_sortie × (1 + k1 u² + k2 u⁴ + k3 u⁶)` retrouve le
déplacement mesuré. Les paramètres `s, k1, k2, k3` viennent du XMP,
et `u = r_sortie/(focale_mm × côté_long_px/36)`. L'échelle au centre
et l'écart de luminosité près des bords se mesurent séparément.

| Photo | Focale | Points recalés | Échelle XMP | Erreur radiale P95 du XMP | Meilleur P95 des six essais de courbe brute | Variation de Y linéarisé entre 75 et 100 % du rayon |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `6V1A0032` | 24 mm | 4 021 | 0,996381 | 1,67 px | 97,20 px, courbe 3 directe | +0,49 EV |
| `6V1A9539` | 105 mm | 2 758 | 0,969038 | 1,07 px | 21,99 px, réciproque de la courbe 1 | +0,35 EV |

La comparaison utilise des points SIFT sur des aperçus réduits
à 2 048 px de côté long, avec les écarts exprimés en pixels du TIFF
original. L'estimation photométrique utilise des fenêtres 5 × 5 après
linéarisation sRGB sur les correspondances valides. Elle décrit le
rendu de Lightroom, qui comprend sa courbe de tons.

Les six essais de courbes brutes prennent chaque courbe Q14 dans le
sens direct ou réciproque, avec interpolation linéaire en position
et l'échelle annoncée par Lightroom. Ils réfutent ces lectures
simples comme carte de distorsion « Paramètres de l'appareil ». Le
bloc XMP donne une carte géométrique mesurable. La dérivation de ses
coefficients et de son échelle depuis le CR3 reste ouverte. Les données
disponibles ne suffisent pas à attribuer les trois courbes aux canaux
de couleur ni à vérifier l'aberration.
[Aide Adobe sur les profils intégrés](https://helpx.adobe.com/x-productkb/multi/lens-profile-support.html)

### Exports manquants et portage

Il y a des références de métadonnées à 45 et 55 mm. Aucun CR3 à
50 mm exact n'a été trouvé dans le dossier `base`.

| Export à ajouter dans `base/objectif` | État attendu |
| --- | --- |
| `6V1A0327-CameraSettings-On.tif` (55 mm) | Camera Settings, distorsion et vignettage à 100, aberration latérale désactivée. Le neutre 16 bits existe. |
| `6V1A0524-CameraSettings-On.tif` (45 mm) | Même réglage pour un deuxième témoin à mi-plage. Le neutre 16 bits existe. |
| `6V1A0032-CameraSettings-On-CA.tif` et `6V1A9539-CameraSettings-On-CA.tif` | Doubles des deux états corrigés existants, avec seulement l'aberration latérale activée. |
| `<nouveau-RAW>-CameraSettings-Off.tif` et `<nouveau-RAW>-CameraSettings-On.tif` | Si la focale de 50 mm exacte est requise, photographier une scène avec lignes et détails aux bords à cette focale, puis exporter les deux états. |

Garder Camera Neutral, la balance telle que prise, les corrections de
tons à zéro, le même cadrage et le TIFF 16 bits sRGB pleine définition
avec métadonnées. Pour séparer les effets lorsqu'une interface
propose les deux quantités, des états supplémentaires permettent
d'isoler la distorsion (100/0) et le vignettage (0/100).

Le portage peut commencer par le décodage du contenu type 14 et les
nœuds de vignettage pour ce couple. Une correction géométrique, un
agrandissement et une correction par canal demandent des mesures
complémentaires avant leur activation. Les fichiers sources et les
exports sont identifiés par SHA-256 dans la preuve. Les courbes
indéterminées y restent identifiées par leur numéro.
[Référence Python](../../../tests/canon_embedded_lens.py) ·
[Cinq vecteurs de parité](../../../tests/fixtures/canon-embedded-lens-parity-v1.json) ·
[Banc TIFF et XMP](../../../tests/audit_embedded_lens_profile.py) ·
[Preuve JSON](../raw/canon-embedded-lens-v001-20261203T184626Z.json)
