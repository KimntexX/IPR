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

## 4 décembre 2026 — Distorsion Canon embarquée et comparaison Lensfun

### Lecture du CTMD dans les logiciels libres

La revue suit le parcours CR3, la lecture des métadonnées et le point où
le moteur sélectionne une correction. Le support d'un boîtier, l'identification
de l'objectif et la lecture d'un modèle optique sont trois capacités distinctes.
Les liens figent les révisions examinées.

| Projet et licence du code examiné | Lecture du CR3 Canon RF et de la correction |
| --- | --- |
| darktable `b06f8be`, GPL-3.0 ou ultérieure | La lecture de corrections par métadonnées couvre notamment Sony, Fujifilm, Olympus et Panasonic. Le module optique propose aussi la base Lensfun. Aucun parcours Canon CTMD 14 dans ces deux points. [Lecture EXIF](https://github.com/darktable-org/darktable/blob/b06f8befdeab32bb9c818df7ef8edb5a69f4c4a4/src/common/exif.cc#L1697) · [Module optique](https://github.com/darktable-org/darktable/blob/b06f8befdeab32bb9c818df7ef8edb5a69f4c4a4/src/iop/lens.cc#L65) |
| RawTherapee `ed85e66`, GPL-3.0 ou ultérieure pour le moteur | Son lecteur Canon entre dans les CTMD de types 7 à 9 pour les MakerNotes. La sélection des corrections depuis les métadonnées couvre DNG, Sony, Fuji, Olympus et Panasonic. [Lecteur CR3](https://github.com/RawTherapee/RawTherapee/blob/ed85e6628fdc7a7ef305cb8c32c7075f70111abf/rtengine/canon_cr3_decoder.cc#L544) · [Sélection des corrections](https://github.com/RawTherapee/RawTherapee/blob/ed85e6628fdc7a7ef305cb8c32c7075f70111abf/rtengine/lensmetadata.cc#L1002) |
| ART `ec05f66`, GPL-3.0 ou ultérieure | Le parcours Canon lit les MakerNotes des types 7 et 8. Le moteur de corrections embarquées prend aussi en charge Nikon Z dans cette révision. La formule Nikon est propre à son format. Aucun chemin pour la table Canon de type 14. [Lecteur CR3](https://github.com/artpixls/ART/blob/ec05f66d8b4235dc430a255fceef4a6ae92633a0/src/engine/canon_cr3_decoder.cc#L454) · [Sélection des corrections](https://github.com/artpixls/ART/blob/ec05f66d8b4235dc430a255fceef4a6ae92633a0/src/engine/lensexif.cc#L700) |
| Exiv2 `95e9f03`, GPL-2.0 ou ultérieure | Le lecteur BMFF décode les blocs TIFF `CMT1` à `CMT4`. La table des MakerNotes Canon expose notamment le modèle du boîtier et de l'objectif. Le parseur BMFF examiné n'a pas de cas CTMD 14. [Lecteur BMFF](https://github.com/Exiv2/exiv2/blob/95e9f03b7ffb95083900a0e19c9bfbb64d4ca29e/src/bmffimage.cpp#L503) · [MakerNotes Canon](https://github.com/Exiv2/exiv2/blob/95e9f03b7ffb95083900a0e19c9bfbb64d4ca29e/src/canonmn_int.cpp) · [Licence](https://github.com/Exiv2/exiv2/blob/95e9f03b7ffb95083900a0e19c9bfbb64d4ca29e/LICENSE.txt) |
| LibRaw `1ff8b4c`, LGPL-2.1 ou CDDL-1.0 | `parseCR3_CTMD` parcourt la piste mais n'entre dans le contenu que pour les types 7, 8 et 9. Le rappel EXIF associé aux MakerNotes n'expose donc pas le type 14. [Lecteur CR3](https://github.com/LibRaw/LibRaw/blob/1ff8b4c4d8c3f752971b8304cc17ed0b532a276e/src/metadata/cr3_parser.cpp#L246) · [Licences](https://github.com/LibRaw/LibRaw/tree/1ff8b4c4d8c3f752971b8304cc17ed0b532a276e) |
| rawler et dnglab `6cb849b`, LGPL-2.1 | Le lecteur conserve le contenu brut des enregistrements CTMD bornés, y compris les types inconnus. Le type 14 n'a pas de décodage optique. Le chemin des opcodes DNG ne fournit pas de conversion depuis ce type Canon. [Lecteur CTMD](https://github.com/dnglab/dnglab/blob/6cb849bf1d9210fa9905cd35591538f5f13745b5/rawler/src/decoders/cr3.rs#L676) · [Conversion DNG](https://github.com/dnglab/dnglab/blob/6cb849bf1d9210fa9905cd35591538f5f13745b5/rawler/src/dng/convert.rs#L513) · [Licence](https://github.com/dnglab/dnglab/blob/6cb849bf1d9210fa9905cd35591538f5f13745b5/rawler/Cargo.toml#L7) |
| ExifTool 13.64 `3d7a053`, termes de Perl (Artistic ou GPL) | Le dictionnaire fournit le nombre de points, les positions, le vignettage et les trois suites Q14 du type 14. Le commentaire laisse la signification des trois suites ouverte. [Table publique `LensCorrectionInfo`](https://github.com/exiftool/exiftool/blob/3d7a0538324e9b04aa8930201b007009491321d2/lib/Image/ExifTool/Canon.pm#L10938) · [Licence](https://github.com/exiftool/exiftool/blob/3d7a0538324e9b04aa8930201b007009491321d2/README#L174) |

### Essais de lecture radiale

Les deux paires TIFF sont celles de la première étude et leurs empreintes sont
vérifiées avant tout calcul. La sélection utilise uniquement `6V1A0032` à
24 mm. Les mesures de `6V1A9539` à 105 mm sont calculées ensuite, avec la
même formule et sans réglage supplémentaire. Ce témoin teste le transfert
entre les focales du corpus historique, avec un seul boîtier et un seul zoom.

Les **216 hypothèses** combinent trois courbes Q14, trois repères (positions
en pixels, position 4096 à la demi-diagonale, dernier nœud à la demi-diagonale),
quatre usages de la courbe (facteur, réciproque, intégrale du facteur et
intégrale de la réciproque), deux sens de transformation et trois échelles
(unité, remplissage sans réduction et champ maximal). Le remplissage calcule
l'échelle maximale qui permet de lire tout le périmètre du rectangle dans les
pixels source en restant dans le domaine des nœuds. Le XMP fournit uniquement
un contrôle en pixels. Aucune hypothèse ne récupère ses coefficients ni son zoom.

Sur le jeu de sélection, 209 hypothèses couvrent toutes les correspondances
et sept exigent une évaluation au-delà des nœuds. Le cas retenu à 24 mm traite
la troisième courbe comme le facteur réciproque d'une carte source vers sortie.
Il inverse ensuite cette carte pour échantillonner le RAW, avec le repère
4096 à la demi-diagonale et une échelle unité. Le seuil fixé pour retenir une
géométrie était de 3 px au P95 sur les deux focales.

| Comparaison en pixels natifs | 24 mm, sélection (4 021 points) | 105 mm, validation (2 758 points) |
| --- | ---: | ---: |
| Hypothèse CTMD figée, P95 absolu | 22,69 px | 142,75 px |
| Hypothèse CTMD figée, médiane signée prédiction − mesure | −10,26 px | +49,26 px |
| Modèle publié dans le XMP, P95 absolu | 1,67 px | 1,07 px |

La distorsion, l'échelle et l'aberration latérale restent non qualifiées
depuis le CTMD. Le vignettage reste la donnée optique identifiée par la
campagne précédente, avec une calibration spécifique au plein format de ce
boîtier. Les exports intermédiaires et ceux avec aberration activée, listés
à la fin de la campagne précédente, restent les témoins utiles à une reprise.
[Banc Python](../../../tests/audit_embedded_radial.py) ·
[Preuve JSON](../raw/canon-embedded-radial-v001-20261204T101244Z.json)

### Lensfun XML sans bibliothèque, étude sur le Sigma 70–200 S018

La base Lensfun `698cc51` contient le boîtier EOS R6 Mark III en monture RF
(facteur de recadrage 1) et le Sigma **Sports 018** en Canon EF. La table de
montures déclare la compatibilité RF vers EF. L'entrée Sigma possède des
calibrations `ptlens`, `pa` et TCA `poly3`. La recherche du RF 24–105 mm
F2.8 L IS USM Z dans les XML de cette révision ne trouve pas d'entrée.
[Boîtiers et montures Canon](https://github.com/lensfun/lensfun/blob/698cc51ba21a6a5e8c1bee8179b7ce4a5c900364/data/db/mil-canon.xml#L234) ·
[Calibration Sigma](https://github.com/lensfun/lensfun/blob/698cc51ba21a6a5e8c1bee8179b7ce4a5c900364/data/db/slr-sigma.xml#L4173)

Un import indépendant peut utiliser un lecteur XML Qt, préparer des objets
optiques exploités par les rééchantillonneurs et appliquer les gains en
lumière linéaire. Les étapes à couvrir sont les suivantes.

1. Indexer marque, modèle, variantes du nom, monture et facteur de recadrage.
   Vérifier la compatibilité de l'adaptateur et lever toute ambiguïté avec les
   autres Sigma 70–200. Conserver l'empreinte et la révision de la base dans
   la sélection et la clé de cache.
2. Construire une carte inverse de coordonnées. Les polynômes `poly3`,
   `poly5` et `ptlens` ont pour variable le rayon dans le repère calibré à
   la demi-hauteur du format paysage. Les rapports rayon source sur rayon
   corrigé se lisent `1 − k1 + k1·r²`, `1 + k1·r² + k2·r⁴` et
   `1 − a − b − c + c·r + b·r² + a·r³` dans le repère de la calibration.
   Le passage au format enregistré utilise la diagonale, le facteur de
   recadrage et le rapport de côtés. Il faut aussi reproduire le changement
   de focale réelle de `poly3` et `ptlens` et distinguer l'agrandissement
   calculé de la distorsion. Une interpolation le long de la focale précède
   la construction de la carte.
   [Repères et transformations](https://github.com/lensfun/lensfun/blob/698cc51ba21a6a5e8c1bee8179b7ce4a5c900364/libs/lensfun/modifier.cpp#L22) ·
   [Coefficients et échelle](https://github.com/lensfun/lensfun/blob/698cc51ba21a6a5e8c1bee8179b7ce4a5c900364/libs/lensfun/mod-coord.cpp#L37)
3. Pour `pa`, le coin du format calibré vaut 1. La transmission vaut
   `1 + k1·r² + k2·r⁴ + k3·r⁶`. Le moteur applique son inverse, après avoir
   contrôlé qu'elle est positive et finie. L'interpolation porte sur la
   focale, l'inverse de l'ouverture et l'inverse de la distance. Pour la
   TCA, composer les cartes rouge et bleue avec la géométrie au moment de
   l'échantillonnage, en gardant le vert comme référence. En TCA `poly3`,
   le facteur par canal vaut `v + c·r + b·r²`. Sur le Sigma à 200 mm,
   les deux facteurs sont constants (`vr`, `vb`).
   [Interpolation par capture](https://github.com/lensfun/lensfun/blob/698cc51ba21a6a5e8c1bee8179b7ce4a5c900364/libs/lensfun/lens.cpp#L1101) ·
   [TCA](https://github.com/lensfun/lensfun/blob/698cc51ba21a6a5e8c1bee8179b7ce4a5c900364/libs/lensfun/mod-subpix.cpp#L296)
4. Garder la base XML identifiable et attribuée à Lensfun. Son régime est
   CC BY-SA 3.0, distinct de la bibliothèque LGPL-3.0. Si une adaptation de
   la base est distribuée, conserver l'attribution et les conditions du
   partage à l'identique. L'essai lit la base à part du dépôt IPR.
   [Licence du projet et de ses données](https://github.com/lensfun/lensfun/blob/698cc51ba21a6a5e8c1bee8179b7ce4a5c900364/README.md#L30) ·
   [Texte CC BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/legalcode)

Le seul témoin Lightroom exploitable ici est la Lune de `6V1A0001`. Les
deux TIFF 16 bits sont à 200 mm, f/9, ISO 640, avec la même netteté, la même
balance, le même profil Adobe Standard et la CA désactivée. Le contrôle
d'empreinte rattache les mesures pixel au relevé LCP précédent. La variante
Lensfun évalue la carte `ptlens` au même point, puis estime son remplissage
à partir des bords et des coins, avec la marge Lensfun de 0,1 %. L'essai
utilise la distance de mesure 1 000 m pour approcher l'infini dans la table
de vignettage. Aucun réglage n'est ajusté sur Lightroom.

| Effet au centre de la Lune, à environ 32 % du rayon vers le coin | Lightroom LCP | IPR LCP | Prédiction Lensfun |
| --- | ---: | ---: | ---: |
| Déplacement radial avec remplissage, relatif au neutre de chaque moteur | +2,037 % | +1,960 % | +2,271 % |
| Variation de luminance linéarisée du rendu / gain optique calculé | +0,0040 EV | +0,0034 EV | +0,0070 EV |

Lensfun prédit un rayon corrigé de **1 378,57 px**, à **+3,15 px** du TIFF
Lightroom. Avant remplissage, son déplacement vaut **−0,101 %**. À cet
endroit, l'agrandissement explique l'essentiel du déplacement visible. Les
EV Lightroom et IPR sont des mesures de rendu, après courbe de tons. Le gain
Lensfun est celui du modèle en linéaire et vaut **+0,134 EV au coin**, où
la photo ne fournit aucune mesure exploitable. Le fond noir et l'aberration
désactivée limitent le test à une observation de géométrie et de luminance
au centre de la Lune.

Les données Lensfun constituent une piste de repli pour ce Sigma. Une scène
avec des lignes vers les bords, un aplat uniforme et des exports isolant
l'aberration latérale seraient nécessaires pour qualifier les trois
corrections sur ce couple. Aucun profil de la base examinée ne résout le cas
du RF 24–105 Z.
[Banc Python](../../../tests/audit_lensfun_sigma.py) ·
[Preuve JSON](../raw/lensfun-sigma-v001-20261204T101244Z.json)
