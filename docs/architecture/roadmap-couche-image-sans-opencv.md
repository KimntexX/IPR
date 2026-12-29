# Roadmap — couche image sans OpenCV

**Décision :** [ADR-0018](../decisions/ADR-0018-independance-decodage-raw-et-couche-image.md),
20 octobre 2026, et volonté réaffirmée par l'utilisateur le 5 novembre 2026 : être le plus indépendant
possible. À partir de **`v0.7.128-beta` (`7ba4fc2`)**, les builds IPR
utilisent la couche image interne. Certains scripts de recherche Python
continuent à utiliser `cv2` (§7). Le dernier tag de production lié à
OpenCV est `v0.7.122-beta` (`67b0ac4`).
Voir [la sortie complète](#cvmat--le-partage-explicite).
Suivi : [issue 29](https://github.com/KimntexX/IPR/issues/29).
Chantier distinct des [décodeurs RAW](roadmap-decodeurs-raw.md), sur sa propre branche durable,
`patch_image_core`, après le palier E1 de la [refonte d'`ImageEditor`](plan-imageeditor-orchestrateur.md).

## 1. Usage mesuré le 5 novembre 2026

Mesuré sur `patch_ui_object_removal` (`82b0a4e`). **Le recensement du 19 octobre, 286 occurrences dans 28 fichiers, ne
tient plus** : l'usage a beaucoup grandi avec l'empilement, le panorama, les masques et la retouche, et le chantier
grandit tant qu'il n'est pas lancé.

| Mesure | Valeur |
| --- | --- |
| Fichiers de `src/` concernés | **90 sur 139** |
| Occurrences de `cv::` | **2 256**, dont 1 890 de types, 269 d'algorithmes, 97 de constantes |
| Modules | `core` (49 inclusions), `imgproc` (42), `imgcodecs` lié mais **jamais utilisé** |
| Tests C++ concernés | 54 fichiers |
| Scripts Python avec `cv2` | 28, d'analyse, hors du produit |
| Poids dans le paquet Windows | **252 Mo sur 343 Mo de DLL** |

**Les fichiers les plus exposés :** `PanoramaFill` (196), `PanoramaGeometry` (183), `DetailProcessing` (163),
`StackAlignment` (142), `CameraProfileEngine` (95), `Geometry` (94), `LocalAdjustments` (88), `Retouch` (87), `StackJob` (84).

### Ce qu'il faut remplacer

| Famille | Fonctions | Occurrences | Difficulté | Comparaison attendue |
| --- | --- | --- | --- | --- |
| Type image | `Mat` | 631 | **Point dur** : comptage de références, vues, alias | Au bit près |
| Petits calculs | `Vec*`, `Matx*`, `Point*`, `Rect*`, `Size`, `Range`, `Scalar` | environ 1 250 | Simple, mécanique | Au bit près |
| Parallélisme | `parallel_for_` | 50 | Simple, mais à concevoir | Au bit près |
| Flous | `GaussianBlur`, `blur`, `boxFilter`, `getGaussianKernel` | 40 | **Performance** : le plus sensible | Tolérance |
| Rééchantillonnage | `resize`, `remap`, `warpPerspective`, `pyrDown` | 29 | **Lanczos, cubique et aire**, performance | Tolérance |
| Dérivées, filtres | `Sobel`, `Laplacian`, `filter2D`, `medianBlur` | 14 | Moyen | Tolérance ou au bit près selon le cas |
| Morphologie | `erode`, `dilate`, `getStructuringElement` | 11 | Simple | Au bit près |
| Algèbre linéaire | `SVD`, `eigen`, `solve`, `determinant` | 10 | **Délicat** : stabilité numérique, géométrie du panorama | Tolérance sur les résultats |
| Mise en correspondance | `matchTemplate` | 3 | Moyen : coefficient normalisé, performance | Tolérance |
| Élémentaire | `split`, `merge`, `cvtColor`, `multiply`, `divide`, `flip`, `rotate`, `checkRange`, `countNonZero`, `minMaxLoc`, `norm`, `mean`, etc. | environ 112 | Trivial | Au bit près |

Rien n'est difficile en soi : **il y a un point dur, le type image, et deux enjeux de performance, flous et
rééchantillonnage**. Tout le reste est du volume.

## 2. Pourquoi c'est aussi une question de fiabilité

L'indépendance n'est pas qu'un principe. Constaté ces derniers jours :

- **OpenCV 4 en CI, OpenCV 5 en local.** `goodFeaturesToTrack` et `boundingRect` ont quitté `imgproc` en version 5, et
  `cv::DIST_L2` et `approxPolyDP` ne s'utilisent pas de la même façon : du code écrit pour l'un casse sur l'autre. Les
  résultats peuvent aussi différer d'une version à l'autre sans erreur.
- **Paquets macOS** ([issue #20](https://github.com/KimntexX/IPR/issues/20)) : une partie des échecs tient aux bibliothèques
  OpenCV à relocaliser.
- **Une dépendance énorme pour peu de chose** : `opencv_world` embarque tout, IPR se sert de deux modules.

## 3. Gains immédiats, sans attendre

**O0 : commencé le 5 novembre 2026, à la demande de l'utilisateur.**

| Action | Gain | État |
| --- | --- | --- |
| Ne plus copier les DLL de débogage ni les modules vidéo d'OpenCV dans le paquet | **172 Mo de DLL en moins ; archive de 122,4 à 74,8 Mo** | Fait sur `patch_image_core` |
| Retirer `imgcodecs` de `CMakeLists.txt` | Une dépendance | Fait |
| Retirer `jpeg`, `png` et `tiff` de `vcpkg.json` | Taille du build | Fait |
| Construire OpenCV réduit à `core` et `imgproc`, pour remplacer `opencv_world` de 80 Mo | À mesurer | À faire : demande une construction propre d'OpenCV sous Windows, et la CI à adapter |

## 4. Paliers

| Palier | Travail | Critère de passage |
| --- | --- | --- |
| **O0** | Gains immédiats ci-dessus | Build et CI verts, rendu identique au bit près |
| **O1** | Audit du partage de données de `cv::Mat` : copies légères, `clone()`, vues, écritures sur tampon partagé | Liste des alias, budget mémoire du poste 16 Go |
| **O2** | `src/image/` : type image et petits calculs, avec passerelle sans copie vers `cv::Mat` | Tests, y compris ASan et UBSan ; empreintes inchangées à l'échange |
| **O3** | Noyaux, chacun contre OpenCV comme oracle, sur images réelles et synthétiques | Tolérances chiffrées **avant** mesure ; performances au moins égales sur 8 threads |
| **O4** | Migration module par module, des feuilles vers le centre | Pour chaque module : parité, puis retrait de la passerelle |
| **O5** | Tests C++ et outils ; retrait d'OpenCV de CMake, CI, vcpkg, paquets et documentation | Build complet sans OpenCV sur toutes les plateformes |
| **O6** | Revalidation photographique | Lumières, détail, optique, géométrie, empilement, panorama ; **validation de l'utilisateur** |

**Ordre de O4 :** `ToneCurve`, `Grain`, `ToneRecovery`, `PerceptualColour`, puis `ColorPipeline`, `Geometry`, `LocalContrast`,
`Dehaze`, `DetailProcessing`, puis `Demosaic`, `RawDevelopment`, `CameraDenoise`, `CameraProfileEngine`, puis `StackMerge`, `StackAlignment`,
`StackJob`, `PanoramaFeatures`, `PanoramaGeometry`, `PanoramaBlend`, `PanoramaFill`, `Retouch`, `LocalAdjustments`, enfin l'éditeur.
La passerelle reste active pendant O4 ; il n'y a jamais deux implémentations **d'un même module** en même temps,
conformément à la règle d'absence de legacy, et elle disparaît à la fin.

### Résultat de O1 : où `cv::Mat` partage ses pixels

Inventaire statique de `src/`, sur `patch_render_chain` (`3f89026`) : 27 `clone`, 5 `copyTo`, 7 vues par lignes ou colonnes,
3 paramètres par valeur, 2 images sur une mémoire externe, 81 sorties par référence modifiable, 132 membres `cv::Mat`,
56 lancements de calcul parallèle. Il donne des candidats et ne prouve rien ; les cas ci-dessous ont été lus un par un.

| Cas | Où | État |
| --- | --- | --- |
| Une recette neutre rend le tampon de la source | `RenderChain::workingImage` ; les trois surimpressions de `preview` clonent avant d'écrire | Sûr, couvert par un test |
| Une fonction peut rendre son entrée | `Geometry::warpRgb` (`Geometry.cpp:226`), `Geometry.cpp:89`, `RawDevelopment::orient` | Sûr tel quel : l'appelant écrit sur une entrée qui lui appartient. **À rendre explicite** |
| Source et destination sur le même tampon | `CameraProfileEngine.cpp:2041` : `geometryCorrected = linearRgb`, puis `cv::remap(linearRgb, geometryCorrected, ...)` | **À traiter à la migration.** Ne fonctionne que si OpenCV copie sa source dans ce cas, comportement interne que je n'ai pas pu lire ici |
| Sortie réutilisée en silence | Les 81 références modifiables : `create` garde le tampon s'il a la bonne taille, même partagé | **Le vrai risque.** Un noyau IPR rendra une nouvelle image ou écrira dans une image dont il a la garde |
| `const` qui ne protège pas | `shared_ptr<const DcpWorkingContext>`, copié ensuite en `denoised = *source.dcpContext` | Sûr par contrat : `CameraDenoise` publie un nouveau tampon, sous test. Rien ne l'imposait dans le type |
| Mémoire externe | `LibRawInput.cpp:17`, `RawDecoder.cpp:740`, `ColorPipeline.cpp:140` (avec `const_cast`) | Sûr : lus sur place ou clonés aussitôt |
| Caches | `RenderStageCache` clone en entrant et en sortant | Sûr ; sa copie se paie à chaque interaction |

**Budget mémoire, poste de 16 Go chargé :** un maître du R6 III, 6 959 × 4 639 en `CV_32FC4`, pèse 516 Mo, et un aperçu de
2 048 pixels 45 Mo. La passerelle ne copie rien : pendant O4, migrer un module n'ajoute pas de tampon.

### Résultat de O2 : le type image

`src/image/`, en C++ standard, sans Qt ni OpenCV, sauf `OpenCvBridge` qui disparaîtra avec lui. **Le type rend impossibles les
erreurs relevées en O1, au lieu de les documenter :**

- pas de copie par affectation : `Image a = b` ne compile pas. Il faut écrire `clone`, `share`, `view` ou `mutableView` ;
- **une image partagée ne change plus jamais** : `share` gèle les pixels pour tous leurs détenteurs, définitivement, et demander
  à les écrire lève une exception, au lieu de modifier ce qu'un autre thread est peut-être en train de lire ;
- une tuile à écrire est une `mutableView`, qui garde l'image vivante ;
- une ligne hors de l'image lève une exception, et ce contrôle par ligne ne coûte rien dans une boucle par pixel.

**Mesuré :** tests C++ sous MSVC, puis g++ 13 sous WSL avec ASan et UBSan, et TSan, tous verts. La passerelle ne copie aucun pixel
dans les deux sens, et un flou gaussien d'OpenCV donne le même résultat au bit près à travers elle, y compris écrit dans nos
pixels. **Limite :** ni ASan ni TSan n'ont tourné sur la passerelle, qui dépend d'OpenCV sous Windows, et aucun module n'est
encore migré, si bien que le coût réel à l'usage reste à mesurer.

### Premier noyau d'O3 : le flou gaussien, le plus sensible

[Preuve](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-gaussian-v001-20261105.json), révision `b026746`, tolérance fixée dans l'outil avant toute
mesure : 1e-5, sous un pas de 16 bits. Médiane de trois essais à 8 threads, 3 canaux, sur un i7-12700K occupé par ailleurs ;
image de synthèse, sans module réel derrière.

| Taille | Sigma | OpenCV | IPR | Rapport | IPR seul sur 1 thread | Plus grand écart |
| --- | --- | --- | --- | --- | --- | --- |
| Aperçu, 2 048 × 1 365 | 1 | 3,1 ms | 7,7 ms | ×2,5 | 19 ms | 2,4e-7 |
| | 3 | 4,0 ms | 8,8 ms | ×2,2 | 32 ms | 3,0e-7 |
| | 10 | 13,8 ms | 19,9 ms | ×1,4 | 114 ms | 3,0e-7 |
| | 30 | 79,4 ms | 87,5 ms | ×1,1 | 529 ms | 3,0e-7 |
| Maître, 6 960 × 4 640 | 1 | 32 ms | 75 ms | ×2,3 | 225 ms | 3,0e-7 |
| | 3 | 47 ms | 102 ms | ×2,2 | 386 ms | 3,0e-7 |
| | 10 | 137 ms | 435 ms | ×3,2 | 1 071 ms | 3,6e-7 |
| | 30 | 796 ms | 1 930 ms | ×2,4 | 4 432 ms | 3,6e-7 |

- **Précision : acquise,** près de 30 fois sous la tolérance, y compris sur les bords et les très petites images.
- **Vitesse : le critère d'O3, « au moins égale », n'est pas tenu.** Sur l'aperçu, le flou reste loin de la cible de 250 ms ; sur le
  maître, à l'export, il coûte deux à trois fois plus. Multiplié par les flous d'une recette, ce n'est pas négligeable à l'export.
- **Ce n'est pas une question d'instructions vectorielles.** Le même fichier compilé en `/arch:AVX2`, drapeau vérifié dans le journal
  de compilation, ne gagne que 0 à 10 %. Traiter la ligne par blocs tenant dans le cache a gagné bien plus, jusqu'à un facteur 2.
- **Sur le maître, 8 threads ne donnent que 2,3 à 3,8 fois un seul thread.** La cause n'est pas établie : le débit mémoire est mon
  hypothèse, non mesurée. L'optimisation peut donc continuer sans intrinsèques.
- **Estimation du chantier :** toujours pas de chiffre sérieux. Ce noyau a pris peu de temps grâce à la spécification d'OpenCV et à
  son rôle d'oracle, mais un seul noyau et un seul module ne disent rien des 90 fichiers.

### Premier module migré : le contraste local

Texture et clarté, soit le plan de luminance flouté avec le bord répété. La couche image gagne ce second bord et l'écriture dans un
tampon existant ; [le noyau reste dans la tolérance](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-gaussian-v002-20261105.json), à 3,6e-7 au plus.
[Preuve de l'export](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/local-contrast-export-v001-20261105.json) : texture 50, clarté 30, TIFF 16 bits en pleine
résolution, médiane de trois exports par le vrai éditeur.

| Photo | Export avec OpenCV | Export avec la couche image | Plus grand écart, sur 65 535 | Valeurs qui diffèrent |
| --- | --- | --- | --- | --- |
| `6V1A0007.CR3` | 2 294 ms | 2 349 ms | 1 | 0,07 % |
| `6V1A0032.CR3` | 2 195 ms | 2 214 ms | 1 | 0,04 % |
| `IMG_6858.CR2` | 1 283 ms | 1 263 ms | 1 | 0,02 % |

- **Sur ce module, le coût à l'export est dans le bruit de la mesure,** alors que le noyau seul reste 2,1 à 2,7 fois plus lent sur une
  photo entière : il ne pèse qu'une petite part de l'export, car les grands rayons passent déjà par une image réduite.
- **Les pixels ne bougent pas à l'œil :** un niveau sur 65 535 au plus, sans modifier les exports neutres.
- **Ce n'est pas une règle générale.** Ces flous ont des sigmas sous 4 ; les modules qui floutent large en pleine résolution, là où le
  noyau atteint ×3,2, restent à mesurer un par un. L'aperçu n'a pas été chronométré. Les redimensionnements de ce module passent
  encore par OpenCV.
- **L'utilisateur a essayé Texture et Clarté le 5 novembre 2026** dans le paquet de test : rien de choquant sur la latence.

### Deuxième module : le curseur « Flou gaussien »

Le cas défavorable, car ce flou large porte sur toute l'image en pleine résolution. [Preuve](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/gaussian-blur-slider-v001-20261105.json) :
curseur au maximum, soit un sigma de 10 pixels, TIFF 16 bits, médiane de trois.

| Photo | Export avec OpenCV | Avec la couche image | Aperçu avec OpenCV | Avec la couche image | Plus grand écart, sur 65 535 | Valeurs qui diffèrent |
| --- | --- | --- | --- | --- | --- | --- |
| `6V1A0007.CR3` | 1 365 ms | 1 554 ms | 191 ms | 200 ms | 1 | 0,10 % |
| `6V1A0032.CR3` | 1 196 ms | 1 393 ms | 190 ms | 191 ms | 1 | 0,05 % |
| `IMG_6858.CR2` | 708 ms | 873 ms | 185 ms | 190 ms | 1 | 0,02 % |

- **Ici le coût se voit à l'export :** 165 à 197 ms de plus, soit 14 à 23 %, curseur au maximum.
- **L'aperçu reste sous 250 ms,** mesuré du changement à la nouvelle image, tout le rendu compris.
- **Les pixels ne bougent pas à l'œil :** un niveau sur 65 535 au plus.

### Modules de rendu : voile, grain, détail, bruit, retouche

La couche image gagne le troisième bord, le dernier pixel répété. **Une erreur de ma part est corrigée au passage :** pour des sigmas
fractionnaires, le rayon pouvait différer d'un pixel de celui d'OpenCV, sans effet visible ; il suit maintenant sa règle exacte, et
[le noyau reste dans la tolérance](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-gaussian-v003-20261105.json).
[Preuve](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-render-modules-v001-20261105.json) : voile 40, grain 30, accentuation 60, bruit 40 et 40, médiane de trois.

| Photo | Export avec OpenCV | Avec la couche image | Aperçu avec OpenCV | Avec la couche image | Plus grand écart, sur 65 535 | Valeurs qui diffèrent |
| --- | --- | --- | --- | --- | --- | --- |
| `6V1A0007.CR3` | 5 349 ms | 5 738 ms | 785 ms | 825 ms | 1 | 0,27 % |
| `IMG_6858.CR2` | 3 099 ms | 3 149 ms | 610 ms | 611 ms | 1 | 0,18 % |

Ces réglages cumulés dépassent déjà 250 ms à l'aperçu avec OpenCV, comme l'utilisateur l'a accepté pour le voile et le bruit de couleur.
La retouche n'est tenue que par ses propres tests, pas par cet export.

### Derniers flous : dématriçage, géométrie, empilement, panorama

La couche image gagne un sigma par axe, pour l'anticrénelage de la géométrie.
[Preuve](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-remaining-modules-v001-20261105.json).

| Mesure | Avec OpenCV | Avec la couche image |
| --- | --- | --- |
| Empilement, 8 vues : recalage, écart résiduel de la 1re vue | 175 points, 0,45630 px | 175 points, 0,45631 px |
| Empilement : bruit restant, vert | 0,350394 | 0,350392 |
| Empilement : fusion | 16,2 s | 16,9 s |
| Panorama, 6 vues : écart moyen, pire paire | 1,8459 px, 3,7795 px | identiques au millionième |
| Panorama : assemblage | 8,1 s | 7,4 s |
| Export avec échelle 70 et aspect −40 | 1 864 et 984 ms | 1 651 et 924 ms |

- **Le recalage et l'assemblage ne changent pas :** mêmes points, mêmes écarts au millionième près, même cadre.
- **Les pixels presque pas :** l'export avec géométrie s'écarte de 6 niveaux sur 65 535 au plus, sur moins de 0,07 % des valeurs.
- **Le dématriçage bouge un peu plus :** jusqu'à 20 niveaux sur 65 535, sur 0,006 % des valeurs au plus. Son poids de zone plate
  amplifie de minuscules écarts du flou, ce qui reste une hypothèse.
- **L'empilement aussi, sur de rares pixels :** jusqu'à 213 niveaux dans un extrait éclairci de deux diaphragmes, soit environ 53 à
  l'exposition réelle, sur 0,06 % des pixels au plus. Le rejet des pixels en mouvement, par seuil, bascule sur quelques pixels. Un
  extrait de comparaison change de place, car l'outil choisit lui-même les zones les plus texturées.
- **Une seule mesure de durée par outil :** les écarts de temps ne départagent pas les deux versions.

### Redimensionnement

Bilinéaire et par zone, comme OpenCV les calcule en flottants, agrandissement par zone et échelles données compris.
[Noyau](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-resize-v001-20261105.json) : 6e-8 au plus du code d'OpenCV. **Intel IPP**, qu'OpenCV appelait
pour certains agrandissements bilinéaires, s'écarte lui-même de ce code jusqu'à 6e-5, soit 4 niveaux sur 65 535 ; l'outil mesure les
deux. [Modules](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-resize-v001-20261105.json) :

- **Exports avec voile, texture et clarté : identiques au bit près**, et aussi rapides.
- **Empilement et panorama : identiques au bit près**, recalage, bruit, cadre et images compris.

**Threads.** Chaque appel du flou lançait jusqu'à sept threads, y compris depuis les tuiles du dématriçage déjà réparties sur des
threads. Ils partagent désormais un seul budget, celui des huit threads ; les pixels ne changent pas.

**Une erreur de mesure évitée.** Deux mesures ont semblé révéler un recul. Le décodage du panorama paraissait passer de 2,5 à
9,7 s : l'outil d'audit gardait en cache les vues déjà décodées, et la première mesure n'en décodait qu'une. Un export paraissait
s'écarter d'un niveau : l'éditeur écrit un `.ipr` à côté des copies, et une mesure partait de ce qu'une autre avait laissé. L'outil
travaille désormais sur des copies neuves.

### Déformations, rotations, symétries, bordures et pyramide

[Noyaux](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-warp-arrange-v001-20261105.json), [modules](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-warp-arrange-v001-20261105.json).

- **Lanczos** lit ses poids au 1/32 de pixel, comme OpenCV : **identique au bit près**, en remap comme en perspective. C'est lui
  qui sert l'export de la géométrie, l'empilement et le panorama ; ces exports sortent identiques au bit près.
- **Bilinéaire et bicubique** : OpenCV 5 ne les arrondit plus au 1/32 et calcule la perspective en flottants simples ; OpenCV 4
  arrondit au 1/32. Les deux ne s'accordent déjà pas. La couche image prend des positions exactes en double : en remap, 7e-7
  d'OpenCV 5 ; **en perspective, jusqu'à 2e-4 sur une texture de bruit, hors de la tolérance de 1e-5**. Cela touche l'aperçu de la
  géométrie, la carte des masques et l'alignement grossier de l'empilement. Choix : ne pas imiter une imprécision qui change d'une
  version d'OpenCV à l'autre.
- **Rotations, symétries, transposition, bordures : identiques au bit près**, aussi rapides qu'OpenCV après une optimisation par
  lignes entières. **La pyramide** : 2e-7.
- **Sur les modules** : recalage de l'empilement identique au millionième, rares pixels jusqu'à 134 niveaux sur 65 535 par
  l'alignement grossier ; panorama aux mêmes points, écart résiduel de 1,8459 à 1,8466 px par la pyramide.
- **Lenteur à reprendre** : Lanczos tourne environ trois fois plus lentement qu'OpenCV ; la fusion de l'empilement passe de 9,2 à
  15,1 s sur 8 vues. Mesure du noyau seul le 10 décembre 2026 : l'écart n'est plus que de 1,3 à 1,6 fois (section
  « Vitesse de Lanczos » plus bas).
- **Une erreur trouvée par la mesure** : la bordure d'une région se faisait en miroir au bord de la tuile, quand OpenCV lit
  l'image autour ; chaque jointure de tuile du dématriçage était fausse. Corrigée avant le commit ; l'oracle compare désormais une
  région aussi.
- **Suivi** : le choix des positions exactes et sa validation à revoir sont tracés dans l'[issue 31](https://github.com/KimntexX/IPR/issues/31).

### Petits filtres : Sobel, Laplacien, médian, moyenne en boîte, minimum et maximum

[Noyaux](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-neighbourhood-v001-20261105.json), [modules](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-neighbourhood-v001-20261105.json).

- **Sobel à 5e-7 ; tous les autres identiques au bit près.** Le médian passe par des réseaux de sélection (19 comparaisons pour
  9 valeurs, 99 pour 25), vérifiés contre un tri complet, égalités comprises ; minimum et maximum lisent aussi les octets.
- **Sur les modules** : exports à un niveau sur 65 535 au plus, exports neutres identiques, empilement identique au bit près ;
  le panorama garde son cadre, son alignement bouge d'une fraction de pixel par les gradients de ses points.
- **La vitesse, mesurée sur l'export avant de conclure.** D'abord 29 % plus lent sur le débruitage de la couleur, les autres réglages
  inchangés. Après réécriture : 9 %. La moyenne en boîte va désormais plus vite qu'OpenCV.
- **Vectorisation vérifiée, et non supposée** (`97b4295`). J'avais attribué la lenteur du médian, du minimum et du maximum à la
  mémoire sans le mesurer ; l'utilisateur l'a mis en doute à raison. Le rapport du compilateur (`/Qvec-report:2`) montrait ces
  boucles laissées en scalaire, par crainte d'un recouvrement entre tableaux lus et écrits. Placées dans de petites fonctions sur
  des pointeurs distincts, elles sont vectorisées ; minimum et maximum parcourent en outre des bandes de colonnes avec un anneau de
  lignes, comme OpenCV, au lieu de repasser plusieurs fois sur l'image. Sobel va aussi vite qu'OpenCV ou plus, le médian 5 x 5
  1,2 fois son temps, minimum et maximum 1,2 à 3,5 fois. Résultats inchangés.

### Arithmétique des pixels

Canaux séparés et réunis, produits, quotients, mélanges, bornes, racines, transformations, masques en octets, et les réductions :
comptage, extrêmes avec leur place, moyenne et écart-type (`93e5ace`).
[Noyaux](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-pixels-v001-20261106.json), [modules](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-pixels-v001-20261106.json).

- **Contre OpenCV : à un arrondi de flottant près, les réductions identiques.**
- **Sur les modules** : exports avec réglages à 5 niveaux sur 65 535 au plus, sur 0,07 % des valeurs ; exports neutres à 24 niveaux
  au plus sur quelques pixels (moins d'un millionième) ; empilement au même bruit à 1e-6 près ; panorama au même cadre, à 7/255 au
  plus sur 0,2 % des pixels.
- **Une écriture dans une région à préserver** : là où OpenCV écrivait dans une région d'une image plus grande, le résultat est
  recopié dans cette région ; la couverture du panorama en dépend.

### Analyse : corrélations, valeurs propres, résolution

Mise en correspondance de blocs, corrélation de phase et sa fenêtre de Hann, vecteurs propres symétriques, Cholesky, valeurs
singulières, déterminant et rotation la plus proche (`6bfeaa2`) : empilement, panorama, profil de l'appareil, grain.
[Noyaux](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-analysis-v001-20261106.json), [modules](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-analysis-v001-20261106.json).

- **Fenêtre de Hann identique au bit près ; algèbre linéaire à 1e-14 ; scores de correspondance à 2e-5, aux mêmes pics.** La
  décomposition en valeurs singulières, par Jacobi, va beaucoup plus vite que celle d'OpenCV, qui calcule une matrice U complète.
- **Corrélation de phase : un critère changé après mesure, et je le signale.** La tolérance fixée d'avance, 1e-3 pixel contre
  OpenCV en flottants simples, ne pouvait pas tenir : sur une texture lisse, OpenCV en flottants simples s'écarte de son propre calcul
  en double de 0,2 à 0,3 pixel, ses hautes fréquences tombant sous la précision du flottant. La couche image calcule en double ; elle
  rejoint OpenCV en double à 1e-4 pixel sur une texture nette, et reste plus près d'OpenCV en flottants simples que lui-même en double.
  L'oracle mesure désormais ces deux écarts.
- **Sur les modules** : exports identiques au bit près (contrôle refait le 6 novembre, voir plus bas) ; empilement aux mêmes points et au même bruit, DNG à 38 niveaux au plus sur
  0,4 % des valeurs ; panorama aux mêmes écarts au dix-millionième, à 11/255 au plus dans l'image, jusqu'à 80/255 dans les bords
  remplis, que le remplissage invente et où de minuscules écarts d'entrée changent le motif choisi.
- **La vitesse** : la mise en correspondance est appelée environ 135 000 fois par empilement de 8 vues. Réécrite pour ajouter huit
  coefficients par passage le long d'une ligne, vectorisée d'après le rapport du compilateur et sans changer l'ordre des sommes, elle
  va 2 à 5 fois plus vite qu'OpenCV sur les petits blocs et 1,35 fois plus lentement sur les blocs de 65 pixels, où OpenCV passe par
  une transformée de Fourier. **L'empilement reste environ 40 % plus long** (14,0 et 14,5 s contre 10,0 et 10,5 s, mesures alternées
  sur une machine chargée) ; l'utilisateur l'a accepté le 5 novembre 2026, l'amélioration viendra plus tard.
- **Une fausse alerte de mesure.** Un premier essai montrait la Lune d'un empilement assombrie de 13 % : l'outil d'audit lit
  `config/raw-normalization.json` depuis le dossier courant, et cette mesure était lancée d'ailleurs. Les mesures partent désormais de
  la racine du dépôt.

### Fils d'exécution et petits types

- **Les 50 `cv::parallel_for_`** passent par `ipr::parallelRows`, qui partage un seul budget de threads avec les noyaux de la couche
  image (`99bffce`). Exports, DNG empilé et panorama : identiques au bit près (exports : contrôle refait le 6 novembre).
- **Les petits types** (`Vec`, `Matx`, `Point`, `Rect`, `Size`, environ 1 250 usages) deviennent ceux de la couche image. Leur
  arithmétique est celle d'OpenCV, expression pour expression : mêmes conversions, même ordre des sommes, division par produit avec
  l'inverse, arrondi au plus proche avec égalité au pair, intersection de rectangles par sa formule, inverse par cofacteurs.
  [Oracle](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-types-v002-20261106.json), [modules](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-types-v001-20261106.json) : chaque opération sur 20 000 valeurs aléatoires et limites,
  **bits identiques**. Seule différence voulue : au-delà de la plage des entiers, OpenCV rend `INT_MIN` quel que soit le signe, la
  couche image la borne la plus proche.
- **Une surprise lue dans le code d'OpenCV** : pour une matrice 3 × 3, `inv(DECOMP_CHOLESKY)` ignore la méthode et inverse par
  cofacteurs. Le débruitage de la caméra le demandait ; il garde exactement le même calcul.
- **Ce qui reste** : `cv::Mat` (environ 625 usages), ses constantes de type et les appels d'OpenCV des tests. Aux jonctions entre les
  petits types et `cv::Mat`, des conversions explicites `ipr::toCv` / `ipr::fromCv` signalent ce qui partira avec `cv::Mat`.

### `cv::Mat` : le partage explicite

**Décision de l'utilisateur, 6 novembre 2026** : `ipr::Image` reste déplaçable seulement. Là où `cv::Mat` partageait ses pixels
sans le dire (masters, contextes du signal caméra, cartes locales, caches, résultats de chargement), une copie est écrite : `share()`
ou `sharedCopy` de la structure, pixels gelés pour tous leurs détenteurs ; qui veut écrire clone. Le partage par pointeur avec copie
locale reste une piste d'optimisation, jugée lourde à maintenir ; elle n'est pas engagée.

Lots, chacun mesuré sur photos ([preuve](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-mat-v001-20261106.json)) :

| Lot | Commit | Résultat |
| --- | --- | --- |
| Briques de la couche (types signés, remplissages, copies, conversions, calcul ligne à ligne, générateur d'OpenCV) | `1bc6927` | Oracle : bits identiques |
| Développement RAW (mosaïque, dématriçage, développement, débruitage caméra) | `ccc412f` | DNG empilé et panorama identiques au bit près |
| Signal caméra (DCP, LCP, DNG de signal, source retenue) | `8bfe718` | Exports, DNG empilé, panorama identiques au bit près |
| Chaîne de rendu, modules, caches, éditeur | `b522b23` | Exports, DNG empilé, panorama identiques au bit près |

- **Arithmétique gardée au bit près.** Les expressions de matrices d'OpenCV deviennent des boucles écrites dans le même ordre.
  L'échelle et le décalage d'une conversion sont appliqués avec un seul arrondi (FMA), comme le font les vecteurs d'OpenCV : sans
  cela, le DNG empilé s'écartait de 40 niveaux sur 0,002 % des valeurs ; avec, identique. Un produit par un nombre garde son
  décalage nul, qui rend +0 pour -0.
- **Le gel a déjà servi.** Deux tests écrivaient, sans le vouloir, dans des pixels partagés : un NaN dans une scène dont le master
  était partagé, une lecture qui passait par l'accès en écriture. Avec `cv::Mat`, ces écritures auraient touché les autres détenteurs ;
  ici elles lèvent une erreur.
- **Une erreur de mesure corrigée.** La sonde d'export n'est pas dans la construction par défaut : jusqu'au lot du signal caméra,
  elle datait du lot de l'arithmétique des pixels. Les exports annoncés pour l'analyse, les fils, les petits types et le
  développement RAW mesuraient donc l'ancien code. Le premier contrôle avec une sonde reconstruite trouve les exports identiques au
  bit près à ceux du lot de l'arithmétique : ces lots sont bien neutres sur les exports. Les mesures vérifient désormais que chaque
  programme mesuré est plus récent que le moteur.
- **La sortie complète, le 7 novembre 2026** ([preuve](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-mat-v002-20261107.json)) :

  | Lot | Commit | Résultat |
  | --- | --- | --- |
  | Empilement (tampon, fusion, alignement, turbulence, job, session) | `01033e2` | Exports, DNG empilé, panorama identiques au bit près |
  | Panorama (points, géométrie, fondu, remplissage, job) et retouche | `bf1549f` | Identiques au bit près, mêmes résidus de géométrie |
  | Sondes de recherche et banc RAW | `1e379c0` | 76 tests sur 76 ; banc RAW 7 sur 7 |
  | Pont, oracles, CMake, CI, vcpkg, paquets | ce lot | Construit sans OpenCV, lancé sans OpenCV dans le `PATH` : identiques au bit près |

- **Ajout à la couche** : `ipr::fourierTransform`, la transformée de Fourier qui servait déjà à la corrélation de phase, pour les
  spectres de l'audit d'empilement ; testée contre la somme directe.
- **Ce que les tests ont perdu ou retrouvé.** Les tests synthétiques tirent leur bruit d'un `std::mt19937` à graine fixe : leurs
  scènes ont changé, leurs tolérances tiennent. Deux vérifications ne vérifiaient plus rien depuis le lot des fils d'exécution, car
  `cv::setNumThreads` ne règle plus nos threads : l'indépendance du remplissage de panorama au nombre de threads (le test vérifie
  désormais qu'un second remplissage donne les mêmes pixels) et l'option `--threads` de la sonde de dématriçage (retirée). La
  variante « OpenCV EA » de cette sonde part avec OpenCV ; les campagnes publiées gardent ses mesures. Le test de contrat du
  débruitage caméra, dans le banc RAW, ne se compilait plus depuis le lot du développement RAW : il passe de nouveau.
- **Les oracles sont supprimés.** Ils comparaient chaque brique à OpenCV ; leurs résultats restent dans les preuves JSON. Les
  premiers tirages du générateur d'OpenCV sont gardés comme valeurs attendues dans `image_pixels_test`.
- **Le banc RAW suit la couche image** : un moteur antérieur à la sortie d'OpenCV se construit avec le banc de sa propre révision.

## 5. Principes de conception

- **Noyaux sans Qt.** `src/image/` ne dépend que du C++ standard, pour ne pas remplacer une dépendance lourde par une autre,
  et pour garder la possibilité d'en faire autant avec Qt plus tard. Le pool de threads en fait partie, branché sur le budget
  adaptatif de 8 threads déjà décidé.
- **Le partage de données est explicite.** Une vue et une copie sont deux choses différentes dans le code.
- **Déterminisme.** Mêmes pixels sur Windows, Linux et macOS, quel que soit le nombre de threads, autant que possible.
  Ce serait un gain réel sur la situation actuelle, à tester en CI.
- **OpenCV a servi d'oracle jusqu'au bout.** Les oracles ont validé chaque noyau, puis sont partis avec OpenCV, le
  7 novembre 2026 ; leurs résultats restent dans les preuves JSON.

## 6. Risques

| Risque | Parade |
| --- | --- |
| **Performance :** OpenCV est très optimisé (AVX2, IPP selon la construction) | Mesurer à chaque noyau ; décision de principe en §7 |
| **Égalité impossible** sur flous et rééchantillonnage : bords et arrondis diffèrent | Tolérances avant mesure. **Toute validation photographique s'en trouve à refaire**, d'où O6 |
| **Alias révélés** par un type différent | O1 avant tout échange, ASan |
| **Algèbre linéaire instable** : le panorama dépend de la qualité du calcul sur 9×9 et sur les matrices normales | Tests sur matrices mal conditionnées ; géométrie retrouvée sur les séries existantes |
| **Campagnes de référence** figées sur le comportement d'OpenCV | Les JSON restent immuables ; une nouvelle campagne en crée de nouveaux |
| **Course avec les fonctionnalités :** chaque lot ajoute du `cv::` | Tout nouveau module utilise les types IPR dès que O2 est livré |
| **Effort sans gain visible** | O0 donne un gain immédiat ; le reste s'étale entre les lots |

**L'estimation initiale de 4 à 8 semaines ne vaut plus** : elle portait sur huit fois moins d'occurrences. Elle sera
refaite après O2, sur la vitesse réellement mesurée, plutôt qu'annoncée maintenant.

## 7. Décisions à prendre

1. **Le critère de vitesse d'O3 : tranché par l'utilisateur le 5 novembre 2026,** après essai de Texture, Clarté et du curseur de flou :
   le coût lui convient, et la migration continue module par module, chacun mesuré. « Au moins égale » reste l'objectif.
2. **Algèbre linéaire.** Écrire les petits solveurs nécessaires, sans bibliothèque : **accepté le 5 novembre 2026.**
3. **Scripts d'analyse Python.** Ils gardent `cv2`, hors du produit : **accepté le 5 novembre 2026.**

## 8. Revalidation photographique P1 — 29 novembre 2026

### Protocole O6

La [campagne de rendu](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-opencv-exit-v001-20261129T171336Z.json)
compare le dernier tag avec OpenCV (`v0.7.122-beta`, `67b0ac4`) à `dev`
(`1213ade`). Le [contrôle de transition](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-opencv-boundary-v001-20261129T171916Z.json)
compare le même tag au premier tag sans OpenCV (`v0.7.128-beta`, `7ba4fc2`).
Le [complément tons et netteté](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-opencv-tones-detail-v001-20261129T173628Z.json)
utilise les mêmes deux tags sur les quatre scènes.
Les trois binaires tournent sous Ubuntu WSL, avec GCC 13.3, Qt 6.8.3 et
LibRaw 0.21.2. Le binaire historique lie OpenCV 4.6.0, une version différente
de l'OpenCV 5.0.0 utilisé pour certaines mesures historiques des noyaux.

La sonde `tests/audit_opencv_exit.py` demande les mêmes recettes aux binaires
reconstruits depuis leurs arbres source. Les quatre RAW utilisent leur
profil Camera Neutral, la balance boîtier et le même catalogue de profils
locaux. Le contrôle lit la déclaration de chaque rendu. Les mesures portent
sur le RGB sRGB 16 bits encodé à la taille de sortie. Le P95 est le 95ᵉ
percentile de la différence absolue maximale entre canaux par pixel.
Le seuil de signalement de 257 DN16 correspond à un niveau sur 255. Il sert
au tri des écarts. La revue visuelle reste nécessaire, particulièrement
pour les franges rares et les bords d'image.

### Rendus par scène

| RAW | Comparaison | Neutre | Ombres +50 | HL −50 | Texture +50 | Netteté 60 | Objectif | Géométrie |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `IMG_7217` (60D) | Transition | 0 | 0 | 0 | 0 | 0 | 55 | 0 |
| `_MG_7597` (60D) | Transition | 0 | 0 | 0 | 0 | 0 | 61 | 0 |
| `6V1A0032` (R6 III) | Transition | 0 | 0 | 0 | 0 | 0 | 82 | 0 |
| `6V1A9539` (R6 III) | Transition | 0 | 0 | 0 | 0 | 0 | 44 | 0 |
| `IMG_7217` (60D) | Dev | 1 801 | 1 999 | 1 626 | 1 607 | 1 846 | 1 963 | 1 735 |
| `_MG_7597` (60D) | Dev | 1 278 | 1 133 | 1 255 | 1 285 | 1 502 | 3 366 | 1 263 |
| `6V1A0032` (R6 III) | Dev | 0 | 0 | 0 | 0 | 3 335 | 17 051 | 0 |
| `6V1A9539` (R6 III) | Dev | 0 | 0 | 0 | 0 | 845 | 5 256 | 0 |

Valeurs en DN16. À la transition, **au moins 99,76 % des pixels** sont
strictement identiques au neutre, avec les tons, la texture, la netteté
ou la géométrie (maximum 30 DN16). Avec la correction d'objectif, le P95
est de 44 à 82 DN16.
Une inspection des pixels rares reste indiquée : sur `6V1A0032`, 0,0495 %
dépassent deux niveaux sur 255 et le maximum atteint 4 694 DN16.
Sur les quatre scènes, les déclarations confirment la géométrie et le
vignettage avec l'option objectif. L'état TCA demandé n'a appliqué aucune
correction latérale dans ce banc. Sa qualification exige une scène et un
profil pour lesquels l'application effective est déclarée.

### Assemblages et déformations

La [preuve d'assemblage](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-assembly-v001-20261129T173247Z.json)
couvre l'alignement grossier sans raffinement local ni turbulence.
Le 60D conserve les quatre vues et le même recadrage 5 190 × 3 449.
Le R6 III conserve les six vues. Le recadrage passe de 4 603 × 6 914 à
4 601 × 6 914 et le pire résidu des vues utilisées de 0,560 à 0,548 px.
Le panorama horizontal du 60D conserve les six vues. Le canevas passe
de 18 456 × 4 225 à 18 458 × 4 226 et le résidu global de 1,850 à 1,833 px.
Le pire résidu parmi les paires monte de 3,771 à 3,878 px. Ces mesures
décrivent le chemin complet depuis le RAW, avec les évolutions postérieures
à la sortie d'OpenCV. La série verticale plein format reste à qualifier.

Pour [#31](https://github.com/KimntexX/IPR/issues/31), la référence proposée
est analytique. L'interpolation bilinéaire utilise les deux poids `1 − t`
et `t` par axe. Le bicubique de Keys utilise `a = −0,75`. À mi-pixel, les
quatre poids valent `[-3, 19, 19, -3] / 32`. Le test compare un signal
impulsionnel à ces valeurs, vérifie le lobe négatif et distingue une
coordonnée fractionnaire exacte d'une coordonnée arrondie sur la grille
d'OpenCV 4. Le calcul de perspective utilise ses coordonnées en double et
les cartes de remappage utilisent des coordonnées en simple précision.
Le [test de noyau historique](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-kernel-warp-arrange-v001-20261105.json)
documente aussi les comparaisons à OpenCV 5.0.

La [campagne de géométrie v002](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-geometry-v002-20261129T173429Z.json)
passe par `ImageEditor` sous Windows. Elle compare l'aperçu et l'export
PNG à la taille d'aperçu après rotation 11°, correction verticale 12
et recadrage. Le P95 atteint **4 DN8** sur les deux boîtiers, avec
et sans masque radial. Les différences de canal alpha représentent
1 173 pixels sur le 60D et 689 pixels sur le R6 III. Elles sont
concentrées dans l'étendue des zones transparentes et de leurs bords.

Le masque de +0,7 EV est sauvegardé sur les deux images. En comparant
les pixels dont la variation entre masque actif et inactif atteint
4 DN8, le recouvrement aperçu/export est de **84,5 %** sur le 60D et
**93,6 %** sur le R6 III. Les centres de ces zones d'effet s'écartent de
5,7 et 6,0 pixels à la taille d'aperçu. Cette mesure dépend du rendu,
de la quantification et du seuil. Elle justifie une comparaison directe
des poids du masque avant de conclure à un déplacement géométrique.

### Écarts à qualifier ou à corriger

1. **60D au neutre.** Les deux scènes s'assombrissent sur `dev` par rapport
   au dernier tag OpenCV. L'écart n'apparaît pas au changement de couche.
   Rejouer l'activation du noir DCP isolément avant d'attribuer l'écart à
   une modification précise. Les évolutions du noir automatique et la
   validation précédente du 60D sont documentées dans le
   [rapport colorimétrique](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/analyses/analyse-base-colorimetrique.md).
2. **Objectif en plein format.** Sur `6V1A0032`, le P95 atteint 17 051 DN16
   sur `dev`, soit environ 66 niveaux sur 255. Le différentiel est beaucoup
   plus faible au changement de couche. Ce cas est prioritaire pour vérifier
   l'entrée LCP choisie, la focale, l'ouverture et la correction de
   perspective à partir d'un export Lightroom apparié ([#26](https://github.com/KimntexX/IPR/issues/26)).
   LibRaw 0.21.2 ne couvre pas la lecture de la distance Canon introduite
   pour 0.22 ou plus. La confirmer sur le build Windows de référence.
3. **Netteté.** Les grandes différences avec le tag historique coïncident avec
   un changement volontaire de modèle après la migration. Le rendu de
   `6V1A0032` est le cas le plus sensible. La sonde conserve aussi le calcul
   après retrait de l'écart au neutre pour vérifier l'effet du réglage.
4. **Aperçu et export.** Examiner l'écart résiduel après le même recadrage
   en contrôlant le rééchantillonnage et la transformation du masque.
   Comparer les cartes de poids dans un référentiel commun avant de modifier
   l'interpolation ou l'ancrage.
5. **Fermeture pendant le développement RAW sous WSL.** Lors des premiers
   essais, la sonde a abandonné à 60 s alors que l'aperçu boîtier était
   affiché. Une fermeture a ensuite signalé une tâche encore active
   après 60 s et la destruction d'un mutex verrouillé. La reprise
   Windows avec une limite plus longue termine. À investiguer côté
   cadenceur et annulation, indépendamment des écarts de pixels.

Les tests ciblés Windows `imageWarpTests`, `editorGeometryTests`,
`editorMasksTests`, `stackTests` et `panoramaTests` passent. La validation
O6 reste partielle en attendant la revue des planches, les vues TCA et
la série verticale R6 Mark III.

Les mentions historiques d'OpenCV sont distinguées de l'implémentation
courante dans le manuel technique français et anglais, la documentation
CI anglaise et la notice des dépendances. Les références mathématiques
et les preuves d'oracle sont conservées.

### Attribution des écarts — 29 novembre 2026, au soir

La [preuve d'attribution](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-attribution-v001-20261129T204159Z.json) rejoue les écarts 1, 2 et 4 avec un
seul binaire Windows (MSVC 2022, Qt 6.11.2, LibRaw 0.22.2) construit depuis
`06755a2`, une étape désactivée par une variable d'environnement d'essai.
Ces interrupteurs ne sont pas commités : leur différentiel est recopié dans
la preuve.

| Étape désactivée | RAW | P95 (DN16) | P95 de la campagne `dev` | Sens |
| --- | --- | ---: | ---: | --- |
| Noir automatique du DCP | `IMG_7217` (60D) | 1 655 | 1 801 | plus sombre |
| Noir automatique du DCP | `_MG_7597` (60D) | 1 195 | 1 278 | plus sombre |
| Noir automatique du DCP | R6 III (2 scènes) | 0 | 0 | — |
| Choix de l'entrée LCP | `6V1A0032` (R6 III) | 19 073 | 17 051 | géométrique |
| Choix de l'entrée LCP | `6V1A9539` (R6 III) | 6 498 | 5 256 | géométrique |
| Choix de l'entrée LCP | `_MG_7597` (60D) | 2 703 | 3 366 | coins plus sombres |

- **60D au neutre.** Le noir automatique du DCP (`5b8bae9`, puis `101bca3`
  et `4ef8797`) explique 92 et 93 % de l'écart. Le Camera Neutral du 60D
  n'a pas d'étiquette DefaultBlackRender, donc le noir automatique
  s'applique ; celui du R6 Mark III porte None. C'est une correction
  voulue, calée sur des exports Lightroom de cinq CR2 du 60D et validée à
  l'œil le 15 novembre. `IMG_7217` perd 0,83 EV au centre : c'est la scène
  de nuit trop sombre suivie par [#38](https://github.com/KimntexX/IPR/issues/38),
  pas une régression de la couche image.
- **Objectif sur 6V1A0032.** Le choix de l'entrée du profil (`f2948c7`)
  explique l'écart, du même ordre que la campagne. Avant cette correction,
  IPR appliquait toujours la première entrée du profil du RF 24-105 F2.8,
  quelle que soit la focale ; l'écart est surtout géométrique (P99 de
  40 506 DN16 pour une moyenne signée de −100). Le choix actuel n'a été
  confronté à Lightroom que sur le 60D (`_MG_7597`, vignetage à 0,003 EV
  près). Pour le R6 Mark III, il faut un export Lightroom de `6V1A0032`
  avec la correction de profil d'objectif ([#26](https://github.com/KimntexX/IPR/issues/26)).
- **Aperçu et export des masques.** Sur une image grise uniforme, les
  centres des cartes de poids d'un masque radial coïncident à 0,06 px
  d'aperçu près, sans géométrie, avec rotation et perspective, puis avec le
  recadrage. Le masque n'est pas déplacé. L'écart de 6 px de la campagne
  vient du seuil de 4 DN8 appliqué au rendu d'une photo, où l'aperçu réduit
  et l'export pleine résolution diffèrent déjà sans masque (P95 de 4 DN8).

Conclusion : aucun de ces trois écarts n'est une régression de la sortie
d'OpenCV. Reste à faire : l'export Lightroom de `6V1A0032`, les scènes de
nuit de #38 et l'arrêt sous WSL (point 5), qui relève de la libération des
tâches à la fermeture.

### Correction d'objectif contre Lightroom — 30 novembre 2026

La [preuve #26](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-lens-0032-v001-20261130T101958Z.json)
compare les deux TIFF Lightroom 9.6 de `6V1A0032` et deux rendus IPR par état.
Les TIFF sont sRGB 16 bits, 4 640 × 6 960, Camera Neutral et balance telle
que prise. Les réglages audités coïncident, avec correction de profil
désactivée dans `base/neutre` et activée à 100 % dans `base/objectif`. La
commande de correction latérale est à zéro dans les deux TIFF. Le binaire
IPR Windows utilise LibRaw 0.22.2, Camera Neutral et la même calibration
sur les deux états. Sa sortie fait 4 639 × 6 959.

**Profil actif.** Le TIFF corrigé déclare `LensProfileIsEmbedded=True`,
`LensProfileName=Camera Settings` et les deux corrections appliquées.
Lightroom utilise donc le profil intégré pour ce rendu. IPR déclare le
fichier LCP installé **Canon (Canon RF 24-105mm F2.8 L IS USM Z) - RAW**.
L'EXIF confirme **24 mm à f/5,6**. La trace du sélecteur IPR montre
l'entrée 80 dans sa liste, indexée à partir de 0, à 24 mm, 4,970854 APEX
et 10 000 m. La distance de cette capture est indisponible pour le
sélecteur, qui prend la distance maximale du profil. Le second modèle
(24 mm, f/4 et 10 000 m) ne pèse que 0,000041 %. [Documentation Adobe sur les profils intégrés](https://helpx.adobe.com/il_en/lightroom/desktop/edit-photos/edit-photos.html)

**Défaut confirmé dans le moteur.** Pour ce CR3 plein cadre, LibRaw
déclare `CameraFormat=APSC` et une focale équivalente 35 mm absente.
`sensorWidthOf()` retourne donc **22,3 mm**. Comme l'entrée du LCP
ne donne pas `FocalLengthX`, la largeur du capteur fixe l'unité de
calcul de la distorsion et du vignettage. L'essai à **36 mm** ne change
que cette échelle et conserve les mêmes pixels dans l'état sans correction.
[Caractéristiques Canon du R6 Mark III](https://shop.canon.ca/en_ca/p/eos-r6-mark-iii-body)

Les résultats reposent sur **2 688 repères communs**, suivis depuis le
rendu neutre avec un contrôle aller-retour et une vérification de la
cohérence spatiale. La couronne extérieure du tableau couvre 70 à 85 %
du rayon centre–coin. La géométrie utilise le cadre non corrigé comme
référence de rayon. Le vignettage utilise le cadre Lightroom corrigé,
avec le gain de chaque logiciel rapporté à son propre centre.

| Mesure dans la couronne extérieure | IPR actuel | IPR, essai à 36 mm | Lightroom |
| --- | ---: | ---: | ---: |
| Écart géométrique médian à Lightroom, sans recalage central | 174,42 px | 2,13 px | — |
| Écart géométrique médian après recalage central | 148,23 px | 5,32 px | — |
| Gain de luminance médian par rapport au centre | +0,20 EV | +0,63 EV | +0,57 EV |
| Médiane de l'écart de gain apparié IPR − Lightroom | −0,40 EV | +0,06 EV | — |

Le témoin sans correction diffère d'environ 1 px dans la couronne
extérieure. Les gains sont mesurés sur la luminance sRGB linéarisée après
rendu, sur des patches de 17 × 17 px. La sélection de luminance exploitable
atteint 84,3 % du rayon du cadre Lightroom corrigé. Les quatre coins
extrêmes restent sans mesure photométrique fiable sur cette scène.
Le JSON conserve les réglages, les coordonnées des repères, les empreintes
et le différentiel de l'instrumentation utilisée pour l'essai.

**À corriger côté moteur.** Fiabiliser la largeur active fournie à
`applyLcp()` lorsque les métadonnées LibRaw contredisent le boîtier et le
format effectif. Qualifier séparément le plein cadre du R6 Mark III, son
éventuel recadrage APS-C et le 60D natif APS-C. Rejouer ce banc après le
correctif, puis étendre la mesure sur plusieurs focales et une scène
avec des coins exploitables. La parité entre le profil intégré et le LCP
installé reste à vérifier sur ces cas. [Issue #26](https://github.com/KimntexX/IPR/issues/26)

### Confirmation du correctif de largeur active — 30 novembre 2026

Le binaire Windows reconstruit depuis `ff7a8d3` (`patch_sensor_width`)
a été comparé aux mêmes TIFF, avec les mêmes empreintes RAW et LCP et
la même recette. La [preuve v002](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-sensor-width-confirm-v002-20261130T113644Z.json)
confirme deux égalités bit à bit sur les pixels RGB 16 bits : le neutre
avec le neutre historique et le rendu corrigé avec l'essai à 36 mm.
Le binaire utilise le calcul de largeur EXIF du correctif sans
interrupteur d'essai.

| Mesure avec `ff7a8d3` | Médiane à la périphérie | Repères |
| --- | ---: | ---: |
| Écart géométrique à Lightroom, avant recalage central | 2,13 px | 54 |
| Écart de gain IPR − Lightroom, rapporté au centre | +0,064 EV | 116 |

Les couronnes restent définies comme dans l'étude v001. La comparaison
des pixels confirme l'essai à 36 mm. Les tests Windows
`exifFocalPlaneTests` et `cameraProfileEngineTests` passent.
L'issue #26 garde la qualification sur plusieurs focales, une scène
dont les coins extrêmes sont exploitables et un CR3 du R6 Mark III
capturé en recadrage APS-C.

### Fermeture pendant la recherche de profils sous WSL — 30 novembre 2026

Le test `editorLifecycleTests --raw-load-audit` a rejoué l'ouverture de
`6V1A9539.CR3` sous WSL, sur la référence `1213ade` puis sur `ff7a8d3`,
qui inclut le correctif de recherche des profils `6b96872`. Chaque cas
utilise un processus neuf, des dossiers XDG vierges et le même catalogue
Adobe. Le test travaille sur une copie temporaire du RAW.

| Mesure | Avant `6b96872` | Après `6b96872` |
| --- | ---: | ---: |
| Fermeture, demandée vers 200 ms pendant le chargement | 60,00 s | 0,90 s |
| Première ouverture, jusqu'à « Image prête » | 112,38 s | 4,46 s |

Les deux essais d'annulation ont fermé pendant que l'aperçu du boîtier
était visible et que le développement était encore en cours. Avant le
correctif, la sonde retrouve la tâche encore active et le mutex détruit
verrouillé. Ces messages disparaissent sur la version corrigée, qui ne
crée aucun sidecar lors de l'annulation. Le test de cycle de vie passe
sous WSL. Cette mesure couvre une exécution par cas et le cache de fichiers
du système n'a pas été vidé. [Preuve WSL](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-profile-shutdown-wsl-v001-20261130T114444Z.json)

### Rejeu O6 et #31 — 5 décembre 2026

Le périmètre stable couvre le Canon EOS 60D et le Canon EOS R6 Mark III.
La référence est `v0.7.122-beta` (`67b0ac4`). Le candidat reprend le
moteur de `dev` `1dcc35b`, sans différence dans `src/`, la configuration
ou le CMake. Les deux binaires sont reconstruits sous WSL Ubuntu 24.04,
GCC 13.3 et Qt 6.8.3, avec LibRaw 0.22.2 pour la référence et 0.22.3 pour
le candidat. La référence charge OpenCV 4.6.0. Les versions LibRaw suivent
les manifestes de calibration respectifs. Leur évolution a deux contrôles
indépendants pour la
[lecture RAW](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/libraw-0223-parity-v001-20261204T225500Z.json)
et le [rendu calibré](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/libraw-0223-calibrated-parity-v001-20261204T230500Z.json).

Les contrôles des tons, du détail, de l'optique et de la géométrie
prennent les quatre RAW du banc de novembre à la racine de `base`.
Ils lisent les pixels en mémoire par `iprRenderServer`. Les deux versions
demandent Camera Neutral et vérifient la déclaration de chaque état.
Une mesure donne le P50, le P95 et le maximum de la différence absolue
du canal RGB le plus éloigné par pixel, en sRGB encodé sur 65 535.
L'intersection à coordonnées égales est signalée lorsque les cadres
diffèrent. La différence d'effet des tons et du détail retranche
l'écart entre neutres. La non-linéarité du rendu maintient une dépendance
à l'image de départ après cette soustraction.

Les outils natifs d'empilement et de panorama utilisent un espace de
travail temporaire. La pile est relue depuis son DNG temporaire par le
serveur de rendu. La comparaison du panorama lit les échantillons
RGB 16 bits avant encodage JPEG, avec le même ajout dans les deux sondes.
Sur le dernier tag, `tests/p1_panorama_reference.py` compile la sonde de
rendu dans le dossier du build, à partir de la commande Ninja d'origine.
Les acquisitions et le moteur restent ceux des commits mesurés.
`tests/audit_p1_revalidation.py` reçoit le dossier `--base` et les deux
serveurs. `tests/audit_p1_assembly.py` reçoit les deux builds et les
dossiers sources. Les planches HTML sont locales et incluent la copie des
réponses et leur téléchargement JSON.

Les trois attributions du 29 novembre restent acquises. Le noir DCP
`5b8bae9`, `101bca3`, `4ef8797` explique l'essentiel de l'assombrissement
du 60D. Le choix LCP `f2948c7` et la largeur du capteur `ff7a8d3` corrigée
par `df93865` expliquent le cas optique déjà comparé à Lightroom. La
mesure directe des cartes de poids des masques trouve 0,06 px entre
aperçu et export. [Preuve d'attribution](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-attribution-v001-20261129T204159Z.json).

#### Référence de déformation pour #31

L'oracle proposé évalue la perspective inverse en double puis le noyau
séparable en double sur une scène de 37 × 29 pixels dont chaque
échantillon est connu. Les deux pondérations utilisent les coordonnées
exactes. En linéaire, le noyau vaut `max(0, 1 − |r|)`. En bicubique, il
s'agit du noyau de Keys avec `a = −0,75`. Les mesures portent sur 775
positions de destination, avec des fractions irrégulières et des taps
hors cadre traités comme zéro. La version remappée compare aux coordonnées
telles qu'elles sont stockées dans les cartes F32. L'impulsion à mi-pixel
et la variation de 0,004 px du test précédent restent couvertes.

| Écart absolu maximal en unités de signal | Perspective | Remappage |
| --- | ---: | ---: |
| Bilinéaire | 1,25 × 10⁻⁷ | 8,91 × 10⁻⁸ |
| Bicubique | 1,02 × 10⁻⁶ | 6,02 × 10⁻⁷ |

La tolérance de 10⁻⁵ reprend celle du banc historique, appliquée ici à
l'oracle analytique. Le premier essai à 10⁻⁶ échouait de 2,3 % en
perspective bicubique. Les poids intermédiaires et la sortie sont en F32.
`imageWarpTests`, `editorGeometryTests` et l'audit synthétique des repères,
bords et hautes fréquences passent sous GCC.
[Audit synthétique](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-geometry-analytic-v001-20261205T105203Z.json)

#### Tons, détail et optique

| État | IMG_7217 · 60D | _MG_7597 · 60D | 6V1A0032 · R6 III | 6V1A9539 · R6 III |
| --- | ---: | ---: | ---: | ---: |
| Neutre | 1 122 / 1 655 / 2 396 | 677 / 1 195 / 5 417 | 0 / 0 / 15 | 0 / 0 / 16 |
| Ombres +50 | 1 294 / 1 837 / 2 627 | 631 / 1 084 / 5 974 | 0 / 0 / 24 | 0 / 0 / 17 |
| Hautes lumières −50 | 792 / 1 501 / 39 656 | 768 / 1 250 / 5 202 | 0 / 0 / 15 | 0 / 0 / 13 |
| Clarté +50 | 1 140 / 1 532 / 20 058 | 638 / 1 177 / 4 804 | 0 / 0 / 16 | 0 / 0 / 20 |
| Voile +50 avec courbe | 565 / 842 / 9 908 | 682 / 985 / 4 945 | 0 / 0 / 39 | 0 / 0 / 17 |
| Netteté 60, rayon 1,5, masquage 35 | 1 125 / 1 698 / 65 535 | 799 / 1 444 / 15 507 | 0 / 3 881 / 39 076 | 0 / 876 / 19 858 |
| Bruit luminance 50 | 1 057 / 1 749 / 2 483 | 677 / 1 184 / 5 128 | 0 / 0 / 16 | 0 / 0 / 14 |
| Bruit couleur 50 | 1 024 / 1 647 / 5 779 | 680 / 1 173 / 2 704 | 0 / 0 / 17 | 0 / 0 / 13 |
| Distorsion et vignettage | 1 288 / 1 820 / 36 547 | 1 597 / 3 225 / 8 617 | 2 418 / 46 176 / 65 241 | 3 005 / 11 027 / 59 287 |

Chaque cellule donne P50 / P95 / maximum en DN16. Le banc compte 32
états de tons, 28 de détail et 8 d'optique. Les quatre sources déclarent
la calibration active dans les deux versions. Les tons et le détail hors
netteté sur le R6 III ont un P95 nul, avec des maxima de 40 DN16 au plus.
La netteté a changé intentionnellement. `f6a31b0` recalibre l'accentuation
et `c7a72f0` modifie le rayon et le masquage. Le banc de migration
comparait la netteté à moteur constant, au niveau du bruit numérique.
[Tons](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-tons-v001-20261205T105519Z.json) ·
[Détail](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-detail-v001-20261205T105519Z.json) ·
[Banc à la frontière](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-opencv-tones-detail-v001-20261129T173628Z.json)

Sur `IMG_7217`, un témoin désactive seulement le noir DCP par le tag
`DefaultBlackRender` sur une copie de travail. Les coefficients
de calibration restent ceux de chaque version. Les deux manifestes
temporaires reçoivent l'empreinte de cette copie et les rendus
déclarent la calibration active. Le pic des hautes lumières passe
de 39 656 à 23 DN16, avec un P95 de zéro. Les noirs, la clarté,
le voile avec courbe et le bruit couleur ont aussi un P95 nul
et des maxima de 11 à 28 DN16. Le témoin confirme l'origine des
grands écarts de ces réglages sur cette scène. La netteté garde
un P95 de 323 DN16 et un maximum de 65 535. 3,72 % des pixels
dépassent 2 niveaux sur 255. Ce dernier état mérite une revue des
zones de fort contraste, même lorsque le noir DCP est neutralisé.
[Témoin de rendu sans noir automatique](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-tone-attribution-v001-20261205T112754Z.json)

Le parcours de bruit choisi pour cette comparaison applique les mêmes
options du serveur sur le signal après les tons. Le choix automatique
du développement signé dans l'application (`ff63496`, puis `2b89b28`)
est une évolution de P6 et suit sa propre qualification.

L'optique est comparée à coordonnées égales, donc un décalage d'un
contour compte dans l'écart de pixels. Sur le R6 III, le témoin
force les deux fichiers Adobe sur le même binaire candidat. À 24 mm,
`6V1A0032` est identique avec les versions 1 et 2 du LCP. Le P95
de 46 176 DN16 reste inchangé avec le **même LCP** dans le tag et
`dev`. Il relève du chemin de correction, en particulier le choix
de l'entrée et la largeur du capteur déjà isolés en novembre
(`f2948c7`, `ff7a8d3`, `df93865`). La mesure du 30 novembre contre
Lightroom (2,13 px et +0,064 EV) donne l'écart au référent externe sur
cette scène. Le rejeu O6 compare deux versions d'IPR.

À 105 mm, `6V1A9539` donne un P95 de 8 520 DN16 avec le même LCP
des deux côtés. Le passage v1 → v2 dans `dev` seul atteint 13 172
DN16 et change le cadrage par `AutoScale` (`e02365f`). La nouvelle
sélection de la version et la migration d'un profil sauvegardé
(`44331a4`) font partie des changements postérieurs au tag. Les
différences de pixels à ces étapes se combinent sans addition des
percentiles. Le remappage bilinéaire de la couche image (`b47f9ca`)
donnait un P95 de 44 à 82 DN16 dans le banc de transition, dont les
paramètres optiques étaient stables.
[Optique](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-optique-v001-20261205T105519Z.json) ·
[Contrôle de sélection LCP](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-lcp-selection-v001-20261205T111207Z.json) ·
[Analyse AutoScale](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/analyses/analyse-optique.md#3-décembre-2026--agrandissement-des-profils-adobe-autoscale)

Sur le 60D, la correction optique combine le changement de rendu du
noir et l'évolution de la sélection des entrées LCP. Aucun des profils
de la campagne n'applique effectivement l'aberration chromatique
latérale dans les deux versions. Les quatre cas TCA servent à tracer
ce refus de couverture et ne permettent pas de juger les franges.

#### Géométrie, aperçu et masques sur quatre RAW

Comparer les deux versions par le serveur donne sur les CR3 un P95
de zéro et un maximum de 19 DN16. Sur les CR2, les P95 du rendu
cadré vont de 1 165 à 1 619 DN16. Cet ordre de grandeur suit le
changement du rendu neutre du 60D.

| RAW | Aperçu / export sans masque | Aperçu / export avec masque | P95 d'écart de l'effet du masque |
| --- | ---: | ---: | ---: |
| IMG_7217 | 1 / 4 / 85 | 2 / 4 / 117 | 2 |
| _MG_7597 | 2 / 7 / 48 | 2 / 7 / 53 | 1 |
| 6V1A0032 | 1 / 19 / 89 | 1 / 20 / 94 | 6 |
| 6V1A9539 | 1 / 4 / 38 | 1 / 4 / 48 | 1 |

Les trois valeurs des deux premières colonnes de mesures donnent
P50 / P95 / maximum en DN8, après réduction de l'export à la taille
de l'aperçu. Le masque radial de +0,7 EV est bien sauvegardé sur chaque
photo. Dans les deux rendus, les pixels partiellement transparents
sont exclus de la comparaison des couleurs. Le masque présente un
P95 proche avec et sans masque, même sur `6V1A0032`. La comparaison
des zones d'effet au seuil 4 DN8 y donne un recouvrement de 46,5 %.
Ce seuil dépend de la texture et de la réduction, et les centres
de ces zones ne mesurent pas la géométrie des cartes de poids. Le
contrôle de 0,06 px du 29 novembre garde cette fonction.
[Géométrie](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-geometrie-v001-20261205T105519Z.json)

Un deuxième contrôle mesure les positions sur les aperçus et les
exports réduits, par corrélation de phase de tuiles opaques de 96 px.
Pour `6V1A0032`, 335 tuiles sans masque et 334 avec masque donnent
respectivement 0,103 et 0,100 px au P95. Le déplacement médian sans
masque vaut −0,006 px en X et +0,005 px en Y. Sur les quatre vues, le
P95 des déplacements reste sous 0,237 px. Le résultat de 19–20 DN8
sur `6V1A0032` est donc une différence d'apparence à regarder à fort
zoom. Le contrôle par tuiles ne montre pas de décalage d'ensemble.
[Repères photographiques](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-geometry-positions-v001-20261205T111621Z.json)

#### Panorama horizontal du 60D

| État | P50 / P95 / max (DN16) | Résidu global du recalage, tag → dev | Pire paire, tag → dev |
| --- | ---: | ---: | ---: |
| Optique active | 1 864 / 5 528 / 33 704 | 1,8504 → 1,8326 px | 3,7705 → 3,8777 px |
| Optique coupée | 854 / 1 402 / 8 749 | 1,82877 → 1,82872 px | 3,59036 → 3,59044 px |

Les six vues sont conservées dans chaque cas. Sans optique, le canevas
est le même, 18 492 × 4 255, et le rectangle gardé mesure 17 758 × 3 068.
Avec optique, les largeurs gardées sont 17 719 et 17 732 px. La
différence de recalage varie surtout avec l'entrée optique. Le chemin avec
correction conserve les évolutions LCP postérieures au tag
(`f2948c7`, `b6ffec3`, `e02365f`). La mesure optique coupée
conserve la différence du noir DCP du 60D, d'où les écarts de rendu
malgré des positions proches. La couche image (`4387cbe`, `bf1549f`)
peut affecter les repères par la pyramide et l'analyse. Le résidu
optique coupée borne son effet apparent sur cette série.

Les deux audits emploient le même catalogue local limité aux DCP Camera
Neutral et aux trois fichiers LCP utilisés pendant cette campagne,
empreintes dans la preuve. La série verticale plein format du R6
Mark III reste à comparer.
[Panorama](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-panorama-v001-20261205T111256Z.json)

#### Empilement et recalage grossier

| Série | P50 / P95 / max (DN16) | Vues utilisées, tag / dev | Écart maximal des homographies sur une grille |
| --- | ---: | ---: | ---: |
| EOS 60D, global | 2 158 / 4 614 / 34 046 | 4 / 4 | 0,452 px |
| EOS 60D, avec champ local | 2 158 / 4 604 / 34 420 | 4 / 4 | 0,452 px |
| EOS R6 Mark III, global | 1 825 / 9 890 / 56 544 | 6 / 6 | 4,410 px |
| EOS R6 Mark III, huit vues avec champ local | 1 687 / 9 736 / 55 381 | 8 / 8 | 3,981 px |

Les RAW et la vue de référence sont les mêmes pour chaque paire. Les
pixels du DNG sont comparés sur l'intersection des recadrages,
replacée dans le repère natif de cette vue. La grille d'homographie
compte 81 positions par vue utile. Pour le R6 III à six vues, le
pire résidu d'ajustement diminue de 0,572 à 0,549 px, tandis que la
différence entre transformations atteint 4,410 px à certaines positions.
Ces métriques répondent à deux questions différentes. La première mesure
l'ajustement aux repères retenus par chaque version. La seconde compare
les positions effectivement proposées par chacune.

Sur le 60D, retirer le champ local change le P95 de 4 604 à 4 614 DN16.
Le gros de l'écart de rendu existe déjà sans le rééchantillonnage
bilinéaire grossier. Sur le R6 III, l'écart de transformation est déjà
mesurable sur les six vues du parcours global. Les décodages de ce
banc assemblent des sources corrigées optiquement et conservent les
changements postérieurs au tag (`f2948c7`, `ff7a8d3`, `e02365f`).
Le développement, le choix des points, la fusion et le rendu du DNG
participent au total. Le port de l'empilement est `01033e2`. Le
rééchantillonnage commun `55af0c2` a déplacé l'appel grossier dans
`StackAlignment`. Aucun essai fin ne permet de répartir le P95
complet de chaque pile entre ces étapes.

Sur la preuve de novembre, le maximum de 134 DN16 concerne
`stack-textured-ev0.png`, avec 0,148 % d'échantillons différents et
0,0171 % au-delà de 16 DN16. Le même type de détail à +2 EV présente
un maximum de 531 DN16. Le changement de couche `b47f9ca` remplace
la projection bilinéaire des valeurs qui servent à estimer le champ
local. Les pixels de la pile sont ensuite rééchantillonnés en Lanczos.
L'empreinte et la position du pic historique ne sont pas dans la
preuve. Le rejeu documente les effectifs au-dessus de 134 et 531 DN16
et localise les pics par bande pour chaque pile complète.
[Empilement](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-empilement-v001-20261205T111747Z.json) ·
[Détail historique du 5 novembre](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/image-layer-warp-arrange-v001-20261105.json)

Le témoin isolé prend le tampon caméra de `6V1A9819` et
l'homographie de sa pile à huit vues. Il applique la même
interpolation aux positions exactes et aux positions arrondies
au 1/32 px sur trois zones de 512 × 512. Les P95 vont de
0,000196 à 0,000311 et le maximum vaut 0,001367, en unités de
racine de luminance caméra. Ce sont les valeurs qui alimentent
la recherche du champ local. Les 134 niveaux du test de novembre
étaient mesurés après fusion et rendu RGB 16 bits. Le témoin
isole l'arrondi sans reproduire ce maximum historique à l'identique.
[Contrôle de l'arrondi](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-stack-rounding-v001-20261205T112754Z.json)

#### État des cases de suivi

[Issue #29, étape O6](https://github.com/KimntexX/IPR/issues/29)

- [x] Produire les six preuves de comparaison entre le dernier tag
  OpenCV et `dev`, sur les situations photographiques disponibles.
- [ ] Valider l'optique sur un cas où une aberration chromatique
  latérale est réellement corrigée, et rejouer un panorama vertical
  du R6 Mark III. Garder la validation photographique globale ouverte.
- [x] Recueillir le contrôle visuel sur les six planches. La géométrie
  de détail de `6V1A0032`, les changements des profils d'objectif, la
  netteté et les deux assemblages sont les cas à regarder en priorité.
  Fait le 5 décembre 2026 : 81 cas sur 86 conviennent à l'utilisateur, et aucun n'est jugé faux. Les tons, le
  détail, l'optique, la géométrie et le panorama du 60D conviennent tous, la netteté comprise. Cinq cas restent
  impossibles à juger :
  - les blancs, les noirs et la courbe de `6V1A0032` ;
  - les deux piles du 60D, mesurées sur `IMG_9429` à `IMG_9432`, qui restent sans verdict visuel. La rafale du
    60D attendue dans #23 est un point distinct.

  Aucune correction de rendu n'est demandée à l'issue de cette revue. [Réponses de l'utilisateur](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-revue-utilisateur-v001-20261205T132953Z.json)

  Le 7 décembre 2026, l'utilisateur juge conformes les trois cas de tons de `6V1A0032` : leur écart
  est nul au 95e centile et de 40 niveaux sur 65 535 au plus. Seules les deux piles du 60D restent
  sans verdict. [Réponses v002](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-o6-revue-utilisateur-v002-20261207T122639Z.json)

[Issue #31](https://github.com/KimntexX/IPR/issues/31)

- [x] Proposer et vérifier l'oracle analytique indépendant d'OpenCV
  pour le bilinéaire et le bicubique.
- [x] Mesurer l'aperçu, l'export et les masques après géométrie sur
  de vraies photos des deux boîtiers.
- [x] Examiner la queue d'écarts de l'empilement et mesurer séparément
  l'effet de l'arrondi du recalage grossier. Le pic historique de
  134 DN16 reste documenté comme une mesure de bout en bout.
- [x] Mesurer la vitesse du noyau Lanczos à données et conditions
  identiques (10 décembre 2026, section suivante).

### Vitesse de Lanczos — 10 décembre 2026

Le noyau seul, mesuré contre OpenCV 4.14 sur les mêmes données : bruit
uniforme de la taille d'un maître (6 960 × 4 640), homographie du type de
l'alignement de l'empilement (0,4°, échelle 1,0015, termes perspectifs),
remap par un champ lisse, 3 et 4 canaux, 1 et 8 threads, sur le poste chargé.
**Les sorties sont identiques au bit près** à celles d'OpenCV 4.14, avant
comme après le changement, avec MSVC comme avec clang.

| 8 threads, 3 canaux (MSVC) | Avant | Après | OpenCV 4.14 |
| --- | --- | --- | --- |
| Perspective (alignement de l'empilement) | 316 ms | 260 ms (−18 %) | 164 à 186 ms |
| Remap (empilement, turbulence, panorama) | 224 ms | 213 ms (−5 %) | 157 à 165 ms |

- **L'écart n'est plus de trois fois** mais de 1,3 à 1,6 fois sur 3 canaux,
  le cas de l'empilement et du panorama. Sur 4 canaux, 1,1 à 1,3 fois en
  perspective et à parité en remap.
- **Le changement retenu** calcule les positions d'un bloc de perspective et
  d'une ligne de remap dans une boucle à part, arrondies sans appel à
  `std::lrint` : le compilateur peut la vectoriser. Un test fixe l'arrondi
  au 1/32 (égalités vers le pair, NaN, positions hors de l'image).
- **Le reste de l'écart tient au compilateur.** MSVC, qui construit le paquet
  Windows, garde la somme 8 × 8 en scalaire. Clang vectorise le même C++
  standard sur les canaux : il rejoint OpenCV en remap sur 3 canaux et le
  dépasse nettement sur 4 canaux (130 ms contre 247 à 264).
- **Essayés puis retirés, faute de gain mesurable :** un lecteur choisi une
  fois par appel plutôt qu'à chaque pixel, des tuiles de 32 × 128 comme
  OpenCV, la somme canal par canal écrite comme OpenCV (plus lente avec
  clang), et `/arch:AVX2` à titre de diagnostic.
- **Non essayés** : des instructions SIMD explicites, ou la construction du
  paquet Windows avec clang-cl. Les deux sortent du C++ standard ou de la
  chaîne d'outils actuelle ; ce serait une décision à part. Le reste de
  l'écart relève du confort (section 4 de la feuille de route de la stable).

[Mesure](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p1-lanczos-speed-v001-20261210T164544Z.json)
