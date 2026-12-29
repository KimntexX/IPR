# Plan — `ImageEditor` en orchestrateur

État : **plan, aucun code**, 5 novembre 2026. Prolonge la décision de l'utilisateur du 19 octobre et la règle
d'[AGENTS.md](../../AGENTS.md) : `ImageEditor` évolue vers un simple cadenceur de modules de traitement.

## 1. Où on en est

Mesuré sur `patch_ui_object_removal` (`82b0a4e`), avec la Retouche.

| Mesure | Valeur |
| --- | --- |
| `imageeditor.cpp` | 3 476 lignes, 187 fonctions, 47 inclusions |
| `imageeditor.h` | 617 lignes |
| Propriétés QML | 50 |
| Commandes QML | 106 |
| Variables membres | 99 |
| Boucles par pixel | 1 accès direct, aucun `parallel_for_` |
| Appels OpenCV | 20, de conversion et de réduction surtout |

**Le traitement d'image est déjà presque entièrement sorti**, dans `ToneRecovery`, `LocalAdjustments`, `Retouch`,
`DetailProcessing` et les autres modules. Ce qui reste est de l'orchestration **mêlée à quatre autres métiers** :

| Métier | Lignes environ | Ce que c'est |
| --- | --- | --- |
| Accesseurs, réglages un par un et divers | 1 180 | 87 fonctions, souvent la même sur 5 lignes |
| Chargement | 500 | `beginLoad`, `applyLoadedImage`, proxy, préchargement, clés de cache |
| Chaîne de rendu | 310 | `renderWorkingImage`, `renderTones`, `renderPreview`, clés d'étages |
| Export et lots | 290 | `exportImage`, `exportFiles`, `exportSelection`, `applyToFiles` |
| Développement RAW et profils | 215 | Options, profils, statut |
| Recette et compagnon | 170 | Sauvegarde, restauration, copier-coller |
| Masques, géométrie, retouche, historique, métadonnées | 410 | Commandes par panneau |

Ces lignes viennent d'un classement par nom de fonction : **c'est un ordre de grandeur**, à affiner au premier palier.

## 2. La cible

```text
QML
 └─ ImageEditor : façade QObject. Tient l'état courant, relie les modules, publie les signaux.
     ├─ RenderChain      fonctions libres : recette + source → image. Aucun état, aucun Qt d'interface.
     ├─ ImageSession     chargement, proxy, préchargement, source courante.
     ├─ EditSession      réglages courants, validation, historique, compagnon.
     ├─ ExportService    export, lots, sélection.
     ├─ RawSelection     développement, profils, statut.
     └─ Panneaux         geometry, masks, retouch (QObject exposés, comme editor.stacking).
```

**Critères de fin**, comme objectifs et non comme preuves : `imageeditor.cpp` sous 800 lignes, aucune boucle par
pixel, aucun appel OpenCV hors types transmis, et un nouveau panneau qui n'ajoute **aucune** fonction à `ImageEditor`.
`StackSession` montre déjà ce modèle : `editor.stacking` est un objet à part, et l'éditeur ne sait presque rien de lui.

**Règle de découpage.** Selon AGENTS.md : des fonctions libres là où il n'y a pas d'état, une classe seulement pour
un état, un invariant ou une ressource. Pas d'abstraction sans bénéfice concret, et pas de découpage pour un score.

## 3. Ordre des paliers

Du plus sûr au plus délicat. Chaque palier est une fusion à part, sans aucun changement de comportement ni de rendu.

| Palier | Travail | Risque | Protection |
| --- | --- | --- | --- |
| **E0** | Filet de sécurité : mesurer la couverture réelle, ajouter les tests manquants, figer l'état de référence | Nul | Suite verte, parité de rendu de référence |
| **E1** | `RenderChain` : sortir `renderWorkingImage`, `renderTones`, `stageKeys`, `cropped`, `maskValues` | **Faible** : déjà statiques | Parité octet par octet sur le corpus. **Fait**, voir ci-dessous |
| **E2** | Réglages par table : un seul accès par nom, à la place des 87 fonctions proches | Faible | Tests existants ; la table pilote aussi recette et clés. **Fait en partie**, voir ci-dessous |
| **E3** | `ExportService` : export, lots, sélection | Moyen : tâches, annulation | Tests d'export et de lot ; fichiers identiques au bit près. **Fait**, voir ci-dessous |
| **E4** | `RawSelection` : options, profils, statut | Moyen | `editorRawDevelopmentTests`, parité. **Fait**, voir ci-dessous |
| **E5** | Panneaux `geometry`, `masks`, `retouch` en objets exposés | Moyen : **contrat QML** | Tests QML ; IHM-CONN à jour ; moteur puis QML sur branche enfant. **Fait**, voir ci-dessous |
| **E6** | `EditSession` : réglages, historique, compagnon | **Élevé** : au centre de tout | Tests d'historique et de restauration ; conversion `.ipr` intacte. **Fait**, voir ci-dessous |
| **E7** | `ImageSession` : chargement, proxy, préchargement | **Élevé** : concurrence, mémoire, latence d'ouverture | `editorImageCacheTests`, mesures d'ouverture, contrôles de ressources. **Fait en partie**, voir ci-dessous |
| **E8** | Reste : façade, nettoyage, retrait de ce qui ne sert plus | Faible | Suite complète. **Fait en partie**, voir ci-dessous |

**E1 d'abord, parce qu'il a le plus de valeur** : c'est lui qui ouvre les trois chantiers suivants.

### État au 5 novembre 2026

Intégré à `dev` depuis la branche `patch_render_chain`, après la retouche B3.
`imageeditor.cpp` passe de 3 476 à 2 917 lignes.

- **E0 :** `render_chain_test` protège désormais le contrat de la chaîne : source partagée pour une recette neutre, refus des sources
  invalides, chaque étage actif, cache sans effet sur les pixels, surimpressions, recadrage. Aucun outil de couverture n'est installé :
  **la couverture n'a pas été mesurée**.
- **E1 : parité sur deux niveaux.** Sur le corpus réel, le serveur de rendu donne des pixels et une déclaration identiques avant et
  après sur [934 états sur 934](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/render-chain-parity-v001-20261105.json), un sur onze des 10 266 états, 29 scènes.
  Sur image de synthèse, les hachages sont identiques sur 26 états à deux échelles, en couvrant ce que le serveur n'exerce pas :
  aperçu, cache, surimpressions, masques, retouche. Cette seconde vérification a été faite avec une sonde temporaire, non conservée.
- **E2 :** 21 fonctions quasi identiques cèdent la place à `setAdjustment` et `AdjustmentTable`, qui porte noms et bornes. **Restent hors de la
  table** la recette, les clés de cache et les 40 fonctions restantes, ce qui demandera plus que ce palier sans risque : à reprendre
  avec E6. Une valeur qui n'est pas un nombre est désormais refusée, seul changement de comportement.

### État au 30 novembre 2026

Branche `patch_editor_sequencer`, issue de `dev` au tag de la largeur de capteur.

- **E3 :** l'export de l'image ouverte, l'export par lot, l'application d'une recette à la sélection et le message de fin de lot
  passent dans l'espace de noms `ExportService`, en fonctions libres : ils ne portent aucun état. L'éditeur garde les commandes,
  leurs vérifications, les tâches et leurs observateurs ; il fournit au service un décodeur, seul lien avec le développement RAW.
  Le générateur d'images de test, le serveur de rendu et la sonde de latence appellent le service directement. `imageeditor.cpp`
  passe de 4 168 à 4 052 lignes, `imageeditor.h` de 803 à 784.
- **Tests :** `export_service_test` couvre le lot (fichier existant gardé, nom libre suivant, échec nommé avec sa raison),
  l'annulation pendant une image, l'absence de contrôleur, de jeton ou de décodeur, la reconstruction pleine résolution qui échoue,
  le refus d'un export sans le débruitage neuronal de l'aperçu, le format refusé, l'application d'une recette (cadrage et balance
  automatique propres à chaque photo, température de prise de vue sans compagnon) et le résumé limité à trois échecs.
- **Parité :** le serveur de rendu donne des pixels identiques au bit près avant et après sur 30 états, 5 scènes (R6 III, R7, 60D)
  et 6 états : neutre, objectif, ombres, clarté, netteté, géométrie avec recadrage. Contrat QML inchangé.
- **E4 :** le choix du développement RAW (profil boîtier, manifeste de calibration et profil d'objectif, chacun épinglé par
  l'empreinte de ses octets, corrections optiques, force neuronale) devient une valeur, `RawSelection::Choice`, que l'éditeur garde
  à la place de treize membres. Des fonctions libres en tirent les options de décodage, la recette, l'identité de cache et les
  textes du panneau RAW ; elles retrouvent une ressource déplacée par ses octets et signalent ce qui a changé depuis
  l'enregistrement. Le nom prévu, `RawController`, cède la place à un espace de noms : le choix ne porte ni ressource ni
  invariant propre. L'éditeur garde le service neuronal, le mode signé de la session et le rechargement. `imageeditor.cpp` passe
  de 4 052 à 3 824 lignes ; `raw_selection_test` couvre empreintes, relocalisation, avertissements à l'ouverture, ressources
  modifiées écartées, options d'un fichier en arrière-plan, identité de cache et textes. Même parité de rendu, 30 états sur 30.
- **E5 :** sur la branche enfant `patch_editor_panels`, en trois commits. Les commandes des panneaux Géométrie, Retouche et
  Masques passent dans `GeometryControls`, `RetouchControls` et `MaskControls`, des `QObject` exposés au QML comme
  `editor.stacking` : `editor.geometryControls`, `editor.retouchControls`, `editor.maskControls`. Chacun construit la valeur
  suivante et la remet à l'éditeur par `PanelHost`, une interface courte : la recette, la taille de la photo, la source de
  l'aperçu et les validations, qui gardent historique, sauvegarde et rendu dans l'éditeur. Le cadrage pendant l'édition du
  recadrage (`cropEditing`), l'affinage des masques et la sélection d'objet par clics restent sur l'éditeur : ils pilotent la
  vue ou des tâches sur l'aperçu, et suivront E7. Le contrat QML change ; le
  [suivi des raccordements](suivi-raccordements-ihm.md) (IHM-CONN-013, 015, 017) est à jour. `imageeditor.cpp` passe de
  3 824 à 3 442 lignes, l'en-tête de 179 à 148 propriétés et commandes exposées. Suite complète, 91 tests sur 91 ; au
  démarrage de l'application, mêmes avertissements QML que `dev`.

### État au 1er décembre 2026

E3 à E5 sont intégrés à `dev` (`5119733`), sans tag, après le rejeu du banc de Codex (section 8.2) et l'essai des panneaux
par l'utilisateur. E6 reprend sur `patch_editor_sequencer`.

- **E6 :** `EditSession` porte l'état d'édition de la photo ouverte : la recette, l'historique, le geste en cours, la
  restauration d'une étape, la lecture seule d'un compagnon venu d'une version plus récente et le presse-papiers des
  réglages. Elle porte aussi les règles qui allaient avec : une étape s'enregistre hors geste et hors restauration ; une
  photo ouverte reprend sa recette et son historique, et une recette enregistrée hors historique (application à une
  sélection) devient une étape ; un collage laisse à la photo son cadrage, ses masques, ses retouches et son mode de
  balance. Cette dernière règle, `RecipeTransfer::ontoPhoto`, sert aussi à `ExportService::applyToFiles`, qui l'écrivait
  une seconde fois. L'éditeur garde les signaux, le rendu, le redéveloppement et l'écriture du fichier. Le contrat QML ne
  change pas. `edit_session_test` couvre l'ouverture avec ou sans compagnon, la lecture seule, la reprise de
  l'historique, l'étape d'une application par lot, gestes et restaurations, la liste des étapes et des instantanés, et le
  collage. Suite complète, 95 tests sur 95. `imageeditor.cpp` passe à 3 398 lignes : le volume restant tient au
  chargement, au rendu et au constructeur, qui relèvent d'E7.
- **E7, en trois temps.** Le nom prévu, `ImageSession`, cède la place à deux pièces.
  - `ImageLoading`, des fonctions libres, porte le travail des tâches : le type du résultat d'un chargement, le décodage
    avec les statistiques de tons partagées, la vérification des profils d'une entrée de cache, ce qu'une photo laisse
    au cache, les corps des tâches de chargement (préchargement repris, cache, profil seul ou fichier entier), de
    préchargement et de développement sans réseau pour la comparaison avant/après. Les outils l'appellent directement.
  - `Prefetcher`, un `QObject`, porte la planification du préchargement : file des voisines, minuterie, tâche
    surveillée, générations qui écartent un résultat annulé, pause sous pression mémoire et reprise par l'ouverture de la
    même photo. L'éditeur lui fournit le cache, une fonction qui soumet la tâche et son état de disponibilité.

  **Reste dans l'éditeur**, faute d'un découpage sans risque à ce stade : l'enchaînement de l'ouverture
  (`beginLoad`, `applyLoadedImage`, révisions, aperçu intégré au RAW, publication de l'original) et le constructeur
  qui raccorde les tâches. Ils lisent et écrivent l'état du rendu, du détail et des panneaux ; les séparer demande
  d'abord de sortir le rendu, à traiter avec E8. `image_loading_test` et `prefetcher_test` couvrent les nouvelles
  pièces ; suite complète, 97 tests sur 97 ; serveur de rendu identique au bit près sur 30 états. `imageeditor.cpp`
  passe à 3 180 lignes.

### État au 2 décembre 2026

E6 et E7 sont intégrés à `dev` (`8cb17ef`), sans tag, après le banc de Codex (sections 8.3 et 8.4) et l'essai de
l'utilisateur. E8 reprend sur `patch_editor_sequencer`, en trois temps.

- **E8a, `RenderJobs` :** des fonctions libres portent le travail des tâches de rendu : l'aperçu sous réservation
  mémoire, le détail en pleine résolution, une tuile et une tuile de l'original, la composition des formes passagères
  de l'aperçu (affinage d'un masque en cours, proposition d'objet), le recadrage d'une vue de détail et la liste des
  tuiles pour le QML. `render_jobs_test` les couvre.
- **E8b :** les douze réactions que le constructeur raccordait en lambdas (fin d'un rendu, d'un détail, d'une tuile,
  d'un chargement, d'un export, d'un lot, changements du cache et de la liste) deviennent des fonctions membres
  nommées. Le constructeur passe à 81 lignes et ne fait plus que raccorder.
- **E8c :** retrait de `releaseCurrentImage`, sans appel depuis le 17 octobre, et de dix-huit inclusions inutiles.

`imageeditor.cpp` passe de 4 168 lignes avant E3 à 3 075. **L'objectif de 800 lignes n'est pas atteint.** Restent
dans l'éditeur : les 36 commandes de réglages et leurs propriétés QML, l'enchaînement de l'ouverture
(`beginLoad`, `applyLoadedImage`), la planification du détail et des tuiles, la sélection d'objet et l'affinage des
masques, qui lisent et écrivent l'état de la vue. Les sortir demande un objet de vue (aperçu publié, détail, tuiles)
et un changement du contrat QML des réglages : à décider avant de poursuivre.

### État au 5 décembre 2026

P3 de la stable reprend sur `patch_editor_sequencer`, depuis `dev` `1dcc35b`. Le contrat QML des réglages ne change pas.

- **E8d, `DetailView` :** la vue pleine résolution du zoom quitte l'éditeur. Cela comprend l'image entière, les tuiles de la
  partie visible, celles de l'original pour la comparaison, leur ordre, leurs clés et le délai de repos. C'est un `QObject`,
  comme `Prefetcher`, qui porte des minuteries et des tâches surveillées. Il atteint l'éditeur par `DetailView::Host` :
  - l'image en pleine résolution ;
  - la recette ;
  - une identité de la source (photo et génération) ;
  - ce qui masque le détail ;
  - l'état du rendu de l'aperçu.

  L'éditeur garde ses propriétés QML, qui renvoient vers lui. `imageeditor.cpp` passe de 3 207 à 2 860 lignes, et
  l'en-tête perd 28 membres. Le banc de Codex donne des pixels identiques au bit près, sur 144 rendus et 24 états de
  l'éditeur ([preuve](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-detail-view-parity-v001-20261205T105612Z.json)) ; `editorDetailTests` couvre
  les tuiles, l'original et la libération.
- **E8e, `ObjectPicker` et `MaskRefiner` :** la sélection d'objet par clics et l'affinage d'un masque quittent l'éditeur.
  Ce sont des `QObject` portant leurs tâches. Ils partagent `ImageToolHost`, qui leur donne la recette, l'aperçu, l'image en
  pleine résolution, la photo ouverte et les validations, et qui rend l'aperçu quand une proposition change. Quand la
  sélection d'objet démarre, elle arrête l'affinage, comme avant. Les commandes QML gardent leur nom. `imageeditor.cpp`
  passe à 2 501 lignes, et l'en-tête perd encore 23 membres. Même banc, au bit près ([preuve](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-object-tools-parity-v001-20261205T111851Z.json)) ;
  `editorObjectSelectionTests` et `editorMasksTests` couvrent les deux outils.
- **E8f :** `ImageListModel`, le modèle du dossier ouvert, prend ses propres fichiers. L'ouverture d'une photo reste
  dans l'éditeur : elle lit et écrit une vingtaine de ses états, et une interface pour les lui rendre n'aurait pas de
  bénéfice. Ses calculs en sortent vers `RawSelection`, en fonctions libres testées :
  - l'avertissement d'une recette enregistrée dans l'autre mode de développement ;
  - le suivi d'un étalonnage mis à jour ;
  - la mémorisation des profils choisis automatiquement ;
  - la condition de réutilisation du signal du boîtier.

  `imageeditor.cpp` passe à 2 348 lignes. Même banc, au bit près.
- **E8g, `PhotoInfo` :** la ligne d'information sous l'image et le panneau d'informations deviennent des fonctions
  libres, à partir des faits lus dans le fichier et des notes de l'utilisateur. `photo_info_test` couvre les formats de
  durée et de focale, les valeurs absentes, la photo en cours d'ouverture et la photo développée. `imageeditor.cpp` passe
  à 2 274 lignes. Même banc, au bit près.
- **E8h, `BeforeDevelopment` :** la vue « avant » de la comparaison sous débruitage IA, c'est-à-dire le même
  développement sans le réseau, devient un `QObject`, comme `Prefetcher`. L'éditeur lui fournit la tâche. Il fait un
  développement à la fois : un souhait plus récent attend la fin du précédent, qui est annulé, et un résultat qui n'est plus
  voulu est écarté. `before_development_test` couvre ces cas, l'échec signalé et le développement déjà à portée de main.
  `imageeditor.cpp` passe à 2 235 lignes. Même banc, au bit près. Le chemin réel avec le réseau (DirectML) reste à
  essayer dans l'application.

**Décision du 5 décembre 2026 :** P3 s'arrête ici pour la v1, sans changer le contrat QML. Sortir les 36 réglages et leurs
propriétés QML vient après la v1 ; ce travail est suivi dans l'[issue #77](https://github.com/KimntexX/IPR/issues/77).

## 4. Ce que ce plan débloque

| Chantier | Lien |
| --- | --- |
| [Sortie d'OpenCV](roadmap-couche-image-sans-opencv.md) | Après E1, la couche image a remplacé OpenCV dans `v0.7.128-beta`. P1 couvre la revalidation photographique avant la reprise du cadenceur. |
| GPU adaptatif ([issue #22](https://github.com/KimntexX/IPR/issues/22), pour la v1) | `RenderChain` est le seul endroit où brancher un second chemin de calcul |
| Aperçu adaptatif | Rendre une zone visible à pleine résolution suppose une chaîne appelable sur une région |
| Masques qui suivent la photo | Les coordonnées sont à un seul endroit |
| Redondances de la release | Déjà reportées à cette refonte |

## 5. Règles d'exécution

- **Protéger avant de déplacer.** Conformément à la règle du 31 octobre, le comportement attendu est couvert par
  des tests avant la refactorisation. Une refactorisation n'ajoute pas de fonctionnalité, et ne se mêle à aucune.
- **Preuve à chaque palier.** Parité de rendu au bit près sur le corpus, JSON horodaté, et le temps d'ouverture et
  de réaction des curseurs, qui ne doivent pas se dégrader. Une boucle déplacée reste dans le même `.cpp` que ses appels.
- **Pas de double implémentation :** l'ancien chemin disparaît dans le même palier.
- **Contrat QML stable jusqu'à E5**, puis mis à jour dans le [suivi des raccordements](suivi-raccordements-ihm.md).
- **Coordination.** Une refonte de ce fichier entre en conflit avec toute branche qui le touche. Fusionner d'abord
  `patch_ui_object_removal`, puis enchaîner les paliers sans laisser de longue branche ouverte. Codex ne touche pas à
  ce fichier à ce jour : à reconfirmer au lancement.
- **Validation.** Aucune fonction nouvelle à valider à l'œil, mais une séance d'usage courant à E6 et E7, où un
  défaut de concurrence ne se verrait pas forcément dans les tests.

## 6. Risques

| Risque | Parade |
| --- | --- |
| Concurrence cachée : le chargement, le rendu et le préchargement se croisent | E6 et E7 en dernier, contrôles de ressources, annulation à chaque point |
| Latence dégradée par une copie introduite en déplaçant du code | Mesures avant et après, poste 16 Go |
| Un seul grand `EditSession` à la place d'un seul grand `ImageEditor` | Vérifier à chaque palier qu'un module a un seul métier ; ne pas viser un nombre de classes |
| Effort sans gain visible pour l'utilisateur | Enchaîner avec un chantier qui en dépend (aperçu adaptatif) pour que le bénéfice arrive vite |

## 7. Décision à prendre

Quand lancer E0 et E1 : je les proposerais **après la validation de B3**, avant B5, pour éviter d'ajouter encore des
commandes à `ImageEditor`. Les paliers suivants peuvent s'intercaler entre les lots, sans bloquer les fonctionnalités.

## 8. Référence P3 avant le déplacement des traitements

La [preuve `p3-sequencer-baseline-v001-20261130T124723Z`](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-baseline-v001-20261130T124723Z.json) fixe le
rendu du moteur `708137c` sur deux scènes du Canon EOS 60D
(`IMG_7217`, `_MG_7597`) et deux du Canon EOS R6 Mark III
(`6V1A0032`, `6V1A9539`). Elle contient 36 états de rendu et six
observations de l'éditeur par photo.

| Parcours | États couverts | Vérification |
| --- | --- | --- |
| `iprRenderServer` | Neutre, développement RAW, balance des blancs, lumière, courbes, couleur, mélangeur, étalonnage, effets, bruit classique et signé, netteté, optique et géométrie | SHA-256 du flux RGB 16 bits, dimensions, profil ICC, déclaration de rendu |
| `editorGeometryTests` | TIFF neutre, puis masque radial à +0,7 EV avec rotation, perspective et recadrage | Aperçu RGBA8 au bit près, octets des exports TIFF, PNG et JPEG, nombre de masques et rotation enregistrés dans le sidecar |

Rejouer la preuve sur l'ancien moteur et le nouveau avec la même version de Qt,
de LibRaw et des encodeurs, le même catalogue de profils et les mêmes RAW.
Compiler les cibles `iprRenderServer` et `editorGeometryTests` en Release,
puis renseigner les variables de chemin `build`, `corpus`, `campaign` et la variable `candidate` avec le SHA du moteur candidat.

```sh
python tests/audit_editor_sequencer.py \
  --server "$build/iprRenderServer" --editor-probe "$build/editorGeometryTests" \
  --base "$corpus" --revision "$candidate" \
  --baseline docs/validation/raw/p3-sequencer-baseline-v001-20261130T124723Z.json \
  --output "$campaign/p3-sequencer-candidat-v001.json"
```

Le script renvoie un code non nul dès qu'un état diffère, y compris si une
observation ou une scène manque. Il exclut l'horodatage et l'empreinte de
l'exécutable des déclarations comparées. Ils restent tracés dans la preuve.
Avec `--smoke`, utiliser une référence créée avec la même option. Le rejeu court retrouve les 20 observations au bit près sur deux RAW.
La référence complète a été établie sous WSL avec GCC 13, Qt 6.8.3 et LibRaw 0.21.2.

Ce lot couvre le parcours classique et le débruitage caméra signé. Les modèles
IA et les scénarios de concurrence gardent leurs validations
dédiées.

### 8.1. Palier E3 — export et sélection

La [référence E3](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e3-v001-20261130T130126Z.json) fixe
le comportement avant l'extraction d'`ExportService`. Le Canon EOS R6 Mark III
sert de photo source et le Canon EOS 60D de destinataire. Les deux RAW sont
copiés dans le répertoire temporaire de la sonde pour préserver les originaux
et leurs sidecars.

- Exporter la photo source retouchée et recadrée en JPEG, PNG, TIFF et DNG.
  Comparer les dimensions et l'empreinte des octets complets.
- Appliquer +0,75 EV et un contraste de +24 aux deux photos sélectionnées.
  Vérifier que la recette du 60D conserve sa balance des blancs, son
  développement RAW, son masque, sa rotation et sa note. Vérifier l'ajout
  d'une étape à l'historique et comparer les empreintes des recettes et
  historiques des deux photos.
- Exporter les deux photos en TIFF dans le même lot. Vérifier le nombre de
  fichiers, les deux empreintes et la conservation d'un fichier déjà présent
  sous le nom prévu.

La commande E3 utilise seulement `editorGeometryTests`. Elle se rejoue avant
et après le déplacement avec le même compilateur, les mêmes bibliothèques,
profils et RAW.

```sh
python tests/audit_editor_sequencer.py --e3 \
  --editor-probe "$build/editorGeometryTests" --base "$corpus" \
  --revision "$candidate" --baseline docs/validation/raw/p3-sequencer-e3-v001-20261130T130126Z.json \
  --output "$campaign/p3-sequencer-e3-candidat-v001.json"
```

Pour les recettes, les octets de `config/raw-normalization.json` font partie
des entrées du test. Le [premier rejeu](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e3-parity-v001-20261130T130528Z.json)
sur `7157926` retrouve les six exports à l'identique. Les deux recettes
diffèrent uniquement par l'empreinte du manifeste RAW dans la recette et
l'historique. Le build de référence hérite d'un checkout Windows en CRLF,
alors que l'instantané Git du candidat fournit les mêmes données en LF.
Le [second rejeu](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e3-parity-v002-20261130T131012Z.json)
aligne les octets du manifeste embarqué avant de comparer intégralement les
recettes et les historiques. Résultat sous WSL avec GCC 13 : huit observations identiques.

### 8.2. Rejeu des paliers E4 et E5 — 1er décembre 2026

Les deux versions candidates partent du même moteur de référence `708137c`.
Comparer séparément la campagne générale et celle des exports. Les mesures
utilisent GCC 13, Qt 6.8.3 et LibRaw 0.21.2 sous WSL, ainsi que les mêmes
profils et les mêmes octets du manifeste RAW que la référence.

| Palier | Révision du moteur | Rendus et observations de l'éditeur | Exports et application à la sélection |
| --- | --- | --- | --- |
| E4, choix du développement RAW | `258885f` | [Preuve E4](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e4-parity-v001-20261201T121308Z.json) | [Exports E4](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e4-export-v001-20261201T121308Z.json) |
| E5, contrôleurs des panneaux | `7a0cf75` | [Preuve E5](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e5-parity-v001-20261201T121308Z.json) | [Exports E5](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e5-export-v001-20261201T121308Z.json) |

`editorRawDevelopmentTests` vérifie la réouverture d'une recette RAW avec
un manifeste mis à jour, les avertissements sur les profils et le cache.
`rawSelectionTests` vérifie la relocalisation par empreinte et le refus
d'une ressource modifiée pour les travaux en arrière-plan. Ces deux tests
utilisent des ressources de test. La campagne photographique utilise les
quatre RAW du 60D et du R6 Mark III.

Pour chaque palier, les 144 rendus et les 24 observations de l'éditeur
concordent à l'identique avec la référence. Les huit observations d'export
et d'application à la sélection concordent aussi. Les quatre tests ciblés passent
sous GCC pour E4 et E5. Les cinq tests supplémentaires des masques,
de la retouche et du viewport QML passent aussi pour E5.

Pour E5, la sonde passe par `editor.geometryControls` et
`editor.maskControls`. La substitution des appels a été vérifiée contre la
sonde du commit E5 avant de reprendre les cas supplémentaires d'export et
d'application à la sélection du commit `97d2d0d`.

### 8.3. Rejeu du palier E6 — 1er décembre 2026

Le candidat `db5117e` reprend E3 à E5 depuis `dev` (`5119733`).
Le banc conserve les quatre RAW et la référence `708137c`, avec le même
environnement GCC 13, Qt 6.8.3 et LibRaw 0.21.2 sous WSL. Le build utilise la
sonde du candidat et le manifeste de normalisation identique à la référence.

Les neuf tests ciblés passent. `editorHistoryTests` et `historyQmlTests`
vérifient Annuler/Rétablir, les instantanés et l'historique restauré à la
réouverture. `editSessionTests` vérifie la reprise d'un compagnon et
l'enregistrement d'une étape lorsque la recette de lot diffère.
`editorBatchTests` vérifie le collage et l'application à la sélection,
notamment la conservation de la balance des blancs de la photo cible.
Sur les RAW réels, la campagne d'export compare les empreintes des recettes
et des historiques après l'application à la sélection. Le collage,
Annuler/Rétablir et les instantanés sont couverts par les tests ciblés sur
des images de test.

Le rejeu retrouve à l'identique les 144 rendus, les 24 observations de
l'éditeur et les huit contrôles d'export et d'application à la sélection.

- [Rendus et observations de l'éditeur](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e6-parity-v001-20261201T175322Z.json)
- [Exports et application à la sélection](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e6-export-v001-20261201T175322Z.json)

### 8.4. Rejeu du palier E7 — 1er décembre 2026

Le candidat `851e2b1` est comparé aux références `708137c` sur les mêmes
quatre RAW avec GCC 13, Qt 6.8.3 et LibRaw 0.21.2 sous WSL. Les deux
exécutions utilisent les mêmes profils et les mêmes octets du manifeste RAW.

Les 144 rendus, les 24 observations de l'éditeur et les huit contrôles
d'export et d'application à la sélection concordent à l'identique.

- [Rendus et observations de l'éditeur](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e7-parity-v001-20261201T181700Z.json)
- [Exports et application à la sélection](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e7-export-v001-20261201T181700Z.json)

Les huit tests ciblés passent sous GCC, dont `imageViewportQmlTests` et
`stackTests` lors de la passe séquentielle. `editorImageCacheTests` vérifie
qu'une ouverture reprend le décodage de la voisine en cours, qu'une voisine
déjà préchargée s'ouvre sans décodage supplémentaire et que ses réglages
individuels sont restaurés. `prefetcherTests` exerce la file et l'annulation.
`imageLoadingTests` vérifie la réutilisation d'un développement en cache
et le choix de l'aperçu sans réseau, y compris si aucun cache ne le contient.
Ces contrôles de cache et de préchargement emploient des fixtures de test.

Sous Windows, `editorNeuralTests` passe avec DirectML et le modèle bêta
épinglé sur `6V1A9539.CR3` à ISO 3200. La vue « Avant » conserve le rendu
sans réseau, la vue « Après » change quand la force est modifiée et la
désactivation restaure exactement le rendu initial. Le test vérifie aussi
la réouverture avec une recette IA.
[Preuve des parcours ciblés](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e7-paths-v001-20261201T182130Z.json).

La cible facultative `openingLatencyProbe` échoue à la compilation sous GCC.
Les lignes 378–388 de `tests/opening_latency_probe.cpp` accèdent toujours à
`m_prefetchTaskActive`, `m_prefetchFile`, `m_prefetchTimer` et
`m_prefetchQueue`, retirés d'`ImageEditor`. Le banc de parité utilise
`iprRenderServer` et `editorGeometryTests`. La latence de navigation sur les
RAW réels reste à mesurer après raccordement de cette sonde.

### 8.5. Rejeu du palier E8 — 1er décembre 2026

Le candidat `82af22e` reprend E6 et E7 depuis `dev` (`8cb17ef`).
Le banc conserve les quatre RAW et la référence `708137c`. Les mesures
utilisent GCC 13, Qt 6.8.3 et LibRaw 0.21.2 sous WSL, ainsi que les mêmes
profils et les mêmes octets du manifeste RAW que la référence.

Les 144 rendus, les 24 observations de l'éditeur et les huit contrôles
d'export et d'application à la sélection concordent à l'identique.

Les huit tests ciblés passent sous GCC. `editorDetailTests` vérifie les
tuiles du rendu courant contre le rendu entier, puis la publication des
tuiles de l'original et leur conservation pendant une retouche.
`editorMasksTests` vérifie que l'affinage apparaît dans l'aperçu sans
modifier la recette ni l'historique, que son annulation restaure l'aperçu
et que son application ajoute une étape. `renderJobsTests` vérifie aussi
la composition des formes temporaires pour les propositions par clic.

Le test de sélection d'objet est rejoué sous Windows avec l'encodeur et
le décodeur SAM bêta épinglés, sur l'image de test du banc. Le clic propose
une zone avant validation. L'annulation laisse la recette intacte et la
validation rend le masque ou la zone de retouche disponible.

Sous GCC, les cibles ordinaires et dix sondes facultatives compilent sur
`82af22e`. La onzième, `demosaicProbe`, emploie la surcharge LibRaw pour
les chemins larges Windows et échoue déjà avec ce code sur `dev`.
Le correctif `b12b7b1` conserve cette surcharge sous Windows et
utilise l'encodage des chemins Qt sous Linux. La compilation complète,
dont `openingLatencyProbe` et les onze sondes, passe avec ce correctif.
`demosaicProbe` termine une mesure AHD sur une copie de `IMG_7217.CR2`
dans un dossier accentué.

- [Rendus et observations de l'éditeur](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e8-parity-v001-20261201T193117Z.json)
- [Exports et application à la sélection](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e8-export-v001-20261201T193117Z.json)
- [Tests ciblés, compilation et modèle de sélection](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/p3-sequencer-e8-paths-v001-20261201T193749Z.json)
