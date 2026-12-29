# Socle d'édition bêta (B0)

Lot B0 de la [feuille de route bêta](roadmap-beta.md) : les contrats communs
aux panneaux Géométrie, Calques, Retouche et aux traitements neuronaux, avant
leurs raccordements. Ce document suit l'inventaire B0.1 de l'existant, les
décisions B0.2, la mise en place B0.3 et le bilan B0.4.

## B0.1 — Inventaire de l'existant (dev `2facc24`, 1er novembre 2026)

### Commandes

`ImageEditor` expose 72 commandes à l'interface (`Q_INVOKABLE`, `imageeditor.h`) :
un setter par réglage (`setBrightness`… `setSharpeningMasking`, courbes,
mélangeur, étalonnage, couleur du point), les remises à zéro, l'ouverture,
la sélection, l'application et l'export par lot, copier/coller, enregistrer,
exporter. Chaque setter borne sa valeur, modifie `m_settings`, puis planifie un
rendu (80 ms) et l'enregistrement du `.ipr` (450 ms).

| Besoin bêta | Existant | Manquant |
|---|---|---|
| Commande annulable | Non : un setter écrit directement l'état | Objet commande (avant/après), regroupement d'un glissement de curseur en une seule entrée |
| Commande d'un panneau | Setters par réglage, nommés pour l'interface | Interface courte par module (B1 Géométrie, B2 Calques…), pas 30 setters de plus dans `ImageEditor` |
| Réglage par nom | `adjustmentValue(name)` en lecture seule | Lecture et écriture uniformes, utiles à l'historique et au copier/coller sélectif |

### Recette et persistance

| Élément | Existant | Manquant |
|---|---|---|
| Recette | `EditRecipe::Settings` (réglages), `RawDevelopment` (DCP, LCP, normalisation, empreintes), `UserImageMetadata` (note, libellé, drapeau) | Opérations ordonnées (calques, géométrie, retouches), références vers des actifs |
| Fichier | `Sidecar` : `.ipr` binaire `QDataStream`, version 9, écriture atomique `QSaveFile`, lecture des versions 1 à 9 avec conversion (décision de l'utilisateur, audit C-13), valeurs bornées à la lecture (C-05) | Format extensible pour des opérations de longueur variable ; stockage des actifs volumineux (masques, retouches calculées) hors du `.ipr` |
| Identité de la source | Taille et date de la photo dans l'en-tête | Empreinte ou identité stable si la photo est déplacée (le `.ipr` suit la photo s'il est déplacé avec elle) |
| Session | `denoiseBeforeProfile` non persisté, volontairement | Décision : l'enregistrer ou non dans la recette |

### Historique

Aucun annuler/refaire : seules la remise à zéro et la relecture du `.ipr`
existent. À créer entièrement : pile d'opérations, regroupement, profondeur,
conservation (session ou fichier), interaction avec copier/coller et lot.

### Tâches longues

| Tâche | Exécution | Annulation | Fin et fermeture |
|---|---|---|---|
| Chargement | `QtConcurrent`, `m_loadWatcher` | Jeton atomique ; demande suivante mise en file | Attendue à la destruction |
| Préchargement | Pool dédié (1 thread) | Jeton + génération | Attendue |
| Aperçu embarqué | Pool dédié (1 thread) | Révision | Pool détruit après ses tâches |
| Rendu | `QtConcurrent`, révision ; le dernier rendu demandé gagne | Pas d'annulation : le résultat obsolète est ignoré | Attendu |
| Export | `QtConcurrent` | Aucune | Attendu |
| Application par lot | `QtConcurrent` | Aucune | Attendue |
| Export par lot | `QtConcurrent` + `QPromise` (progression) | Jeton atomique | Attendu |

Mémoire : `ImageCacheController` réserve un pic estimé avant chaque tâche
lourde (file d'attente FIFO, pression mémoire, refus explicite) et libère la
réservation sur tous les chemins (`qScopeGuard`). Il manque un contrat commun :
état, progression, annulation, révision de source et de recette, publication
atomique du résultat, file partagée et budget VRAM pour B4.

### Caches

| Cache | Clé | Contenu | Invalidation |
|---|---|---|---|
| `DecodedImageCache` (via `ImageCacheController`) | Fichier, taille, date, balance auto, DCP + empreinte, manifeste, LCP + empreinte, options optiques, signal caméra | Master développé ou proxy 2048 px, signal caméra | Clé ; LRU sous budget (25 % de la RAM, plafond 8 Gio) ; pression mémoire |
| `RenderStageCache` | Réglages des étages, cumulés | Sorties des étages coûteux de l'aperçu (tons, couleur, bruit, contraste local, voile) | Changement de source ou d'échelle ; au plus deux sorties gardées |
| `PreparedProfileCache` | Chemin et type du profil | DCP/LCP analysés | LRU 64 Mio, 16 entrées ; chargement unique partagé |
| `ThumbnailProvider` | Fichier visible | Vignettes du ruban | Fenêtre visible seulement |

À ajouter : les entrées géométrie, masques, modèle neuronal et paramètres dans
les clés ; des caches d'opérations locales (calques, retouches) avec leurs
propres invalidations.

### Coordonnées et géométrie

- L'orientation EXIF est appliquée au décodage (RAW : `RawDevelopment::orient` ;
  rasters : `setAutoTransform`). Le master est donc déjà orienté.
- Les corrections d'objectif (LCP) sont appliquées au développement, avant le master.
- La couleur du point prend des coordonnées normalisées [0, 1] sur l'aperçu.
- Il n'existe ni espace « document » (après recadrage ou rotation) ni
  transformation inverse : à définir pour B1 (poignées, recadrage) et B2
  (pinceaux, masques), puis tenir aperçu, proxy et export cohérents.

### Ordre de rendu et domaines couleur

Master Rec.2020 linéaire, alpha droit (non prémultiplié). Étages, dans
`renderWorkingImage` :

1. tons : signal caméra (balance, exposition, débruitage avant profil
   expérimental) → DCP, puis gris, exposition, contraste, balance, ombres et lumières ;
2. couleur perceptive : vibrance, saturation, mélangeur, couleur du point, étalonnage ;
3. réduction du bruit ;
4. texture et clarté ;
5. voile ;
6. courbes, flou, netteté, grain.

Export : même chaîne en pleine résolution (`pixelScale` 1), puis sRGB ou DNG
linéaire. La géométrie (B1) et les calques (B2) n'ont pas encore de place
dans cet ordre : à fixer en B0.2 (par exemple, géométrie après les étages
globaux et avant les calques, à justifier).

### Plusieurs sources

Rien : une seule image ouverte à la fois, aucun dossier tampon. Le contrat
multi-source (B7 empilement, B8 panorama, B9 HDR) reste à écrire.

### Tests qui protègent déjà ces points

`sidecarTests`, `editorBatchTests`, `folderRefreshTests`, `imageExportTests`,
`editorImageCacheTests`, `imageCacheControllerTests`, `renderStageCacheTests`,
`preparedProfileCacheTests`, `thumbnailProviderTests`, `editorLifecycleTests`,
`editorRawDevelopmentTests`. Aucun ne couvre l'annulation, l'historique ou des
opérations ordonnées : ils sont à écrire avec B0.3.

## Décisions B0.2

Prises avec l'utilisateur le 1er novembre 2026 : voir
[ADR-0021](../decisions/ADR-0021-socle-edition-beta.md). Questions d'origine :

1. **Stockage des actifs volumineux** (masques, retouches calculées) : à côté
   du `.ipr`, dans un dossier caché par photo, ou dans un dossier de projet.
2. **Historique** : profondeur, et conservation pendant la session seulement
   ou avec la photo.
3. **Débruitage avant profil** : l'enregistrer dans la recette ou non.
4. **Place de la géométrie et des calques** dans l'ordre de rendu.
5. **Format du `.ipr`** pour des opérations ordonnées : prolonger le binaire
   versionné (avec conversion des anciennes versions) ou passer à un format
   structuré, toujours avec lecture des versions précédentes.

## Navigation entre les panneaux

Retenue par l'utilisateur le 1er novembre 2026 (maquette A) : le panneau de
droite reçoit des intercalaires à icônes sur toute sa largeur, collés au panneau,
l'onglet actif ouvert sur lui, avec un petit congé aux angles du haut et le nom du
panneau au survol : Réglages, Géométrie (B1),
Masques (B2), Retouche (B3), puis Assembler (B7 à B9 : empilement, panorama
horizontal et vertical, fusion HDR), qui crée une nouvelle image en tâche de
fond. Un onglet n'apparaît qu'avec la livraison de son panneau. Les curseurs et
contrôles des panneaux reprennent les composants existants de l'interface.
L'histogramme reste dans l'onglet Réglages seulement ; les sections de cet
onglet se replient, avec une flèche plus grande qu'aujourd'hui.
Raccordement QML sur `patch_ui`.

## B0.3 — Mise en place (branche `patch_editing_core`)

Choix techniques : [ADR-0021](../decisions/ADR-0021-socle-edition-beta.md).

1. **Exécuteur de tâches** (`src/tasks/TaskRunner`) : priorités interactive,
   premier plan et fond, progression, annulation coopérative, révision par
   canal, fermeture bornée. Les sept mécanismes de l'inventaire B0.1 y sont
   migrés (2 novembre 2026), avec une priorité par canal : interactive pour le
   chargement, l'aperçu embarqué et le rendu, premier plan pour l'export et les
   lots, fond pour le préchargement. La fermeture attend une minute au plus ; ce
   que les tâches atteignent (contrôleur mémoire, cache d'étages) leur est partagé,
   de sorte qu'une tâche bloquée laissée en vie ne touche pas un objet détruit. Les
   jetons d'annulation et les révisions de l'éditeur restent en place. Sur trois CR3
   réels, 2 novembre 2026 : ouverture 3,0 s, rendu 0,67 s, export TIFF 8 s et export
   par lot 11 s, comme avant la migration (`d8d922d`) ; fermeture pendant un
   développement en 1 s au plus ; sous mémoire simulée libre, les deux voisines sont
   préchargées et la suivante s'ouvre en 0,8 s au lieu de 2,8 s. Sur la machine réelle,
   au-delà de 80 % de RAM utilisée, le préchargement reste coupé, comme prévu.
2. **Recette CBOR** (`src/core/Sidecar`, `src/core/RecipeCodec`) : format 10 en
   sections nommées ; anciens `.ipr` 1 à 9 lus et convertis au premier
   enregistrement ; fichier plus récent ouvert en lecture seule. L'outil
   d'analyse `iprSidecarDump FICHIER.ipr` en donne une lecture JSON pour le
   débogage, historique ouvert ; il ne fait pas partie de la production.
3. **Historique** (`src/core/EditHistory`) : instantané complet de la recette
   par étape, 100 étapes, instantanés nommés, enregistré compressé dans le
   `.ipr`. Un geste encadré par l'IHM (appui puis relâchement d'un curseur)
   fait une seule étape, choix de l'utilisateur du 1er novembre 2026. Les choix
   de développement (profil, calibration, objectif, mode) font partie de la
   recette : l'étape naît à la fin du développement, et annuler redéveloppe. Le
   mode réellement utilisé (standard ou signé) est enregistré ; une photo rouverte
   le reprend, en le signalant s'il diffère de celui de la session, et l'export par
   lot le respecte. Sans mode enregistré (anciens `.ipr`), celui de la session vaut.
   Raccordement IHM : IHM-CONN-012 du
   [suivi des raccordements](suivi-raccordements-ihm.md).
4. **Cartes de valeurs locales** (`src/core/LocalValues.h`) : par réglage, un
   flottant par pixel du rendu, dans les unités du curseur global ; le module
   applique en chaque pixel la valeur globale plus la valeur locale. Sans carte,
   le chemin global est inchangé au bit près.
   - 4a, fait : exposition (signal caméra avant DCP, et module `Exposure` sans
     DCP), contraste (somme bornée à [-100, 100]), saturation et vibrance.
     Sans carte, rendu identique à l'octet à celui de `d8d922d` : 203 rendus
     sur 203 (29 RAW de la racine de base, états neutre, exposition +1 et -0,5,
     contraste +50 et -50, saturation -50, vibrance +50), serveur de rendu en
     mémoire, 2 novembre 2026.
   - 4b, fait : ombres, noirs, hautes lumières et blancs (une courbe par
     combinaison de valeurs présente, au demi-cran, 1024 au plus), température
     et nuance (une matrice par combinaison sans signal caméra, 5 K et 1 cran ;
     avec DCP, gains et illuminant du profil par combinaison, 25 K et 1 cran, 512
     au plus). Température locale en kelvins, ajoutée à la cible globale : le
     curseur de masque de B2 décidera de sa présentation.
   - 4c, fait : texture et clarté (gain par pixel sur des bandes qui ne dépendent
     pas du réglage), netteté (quantité seule, comme le curseur de masque de
     Lightroom), voile (changement de tons calculé à 8 valeurs au plus, mélangé par
     pixel) et bruit (filtres à 5 valeurs au plus, mélangés par pixel).
   - Sans carte, rendu identique à l'octet à celui de `d8d922d` : 435 rendus sur
     435 (29 RAW de la racine de base, états neutre, exposition, température,
     nuance, ombres, noirs, hautes lumières, blancs, texture, clarté, voile à +50
     et -25, bruit de luminance et de couleur, netteté), 2 novembre 2026.
   - Coût mesuré le 2 novembre 2026 (8 threads, carte en dégradé, scène de synthèse,
     global puis local, en ms) :

     | Module | 2048 x 1365 | 6000 x 4000 |
     | --- | --- | --- |
     | Ombres | 100 puis 23 | 842 puis 122 |
     | Température | 6 puis 10 | 49 puis 58 |
     | Texture | 45 puis 51 | 420 puis 476 |
     | Netteté | 18 puis 22 | 254 puis 249 |
     | Bruit de luminance | 50 puis 92 | 461 puis 792 |
     | Voile | 260 puis 715 | 352 puis 551 |
     | Bruit de couleur | 221 puis 649 | 2022 puis 5792 |

     Le chemin local des tons est plus rapide que le global, qui reste sur un seul
     thread. Voile et bruit de couleur dépassent 250 ms sur l'aperçu, en global
     déjà ; ils sont repris du cache d'étages tant que leurs réglages ne changent
     pas. En local, B2 devra prévoir différé ou progression, et réserver la mémoire
     du bruit (jusqu'à 60 octets par pixel pendant le rendu, 1,4 Gio à 24 Mpx).
   - Le passage des cartes dans la chaîne de rendu, avec leurs clés de cache,
     se fait avec les masques (B2), seuls producteurs de cartes.

## B0.4 — Bilan (2 novembre 2026)

Suivi des validations partielles : [issue #21](https://github.com/KimntexX/IPR/issues/21).
Critères : [§ 3 et § 11 de la feuille de route](roadmap-beta.md#3-b0--socle-commun-avant-les-panneaux).

| Critère | État | Preuve |
| --- | --- | --- |
| Rendu identique sans nouvelle opération | Validé par mesure : 870 rendus sur 870 identiques à l'octet à `dev` `2facc24` (29 RAW CR2 et CR3, 30 états dont le développement signé) | [JSON de parité](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/b0-foundation-parity-v001-20261102T131536Z.json) |
| Annuler, rétablir, retirer une étape, instantanés | Validé par tests ; panneau accepté visuellement par l'utilisateur le 2 novembre | `editorHistoryTests`, `editHistoryTests`, `historyQmlTests` |
| Sauvegarde et relecture, conversion des anciens `.ipr` | Validé par tests et sur 50 `.ipr` réels (champs de la recette relus, rendu de la recette convertie non comparé) . Complété le 3 décembre 2026 (section suivante) : 149 `.ipr` réels, dont les 19 sans photo, et des fichiers des versions 7 et 8 écrits par le code de leur époque | `sidecarTests`, [JSON de conversion](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/b0-sidecar-conversion-v001-20261102T131357Z.json) |
| Recette invalide | Validé par tests : document tronqué, valeur non finie, valeurs bornées, historique abîmé écarté sans perdre la recette, fichier plus récent en lecture seule | `sidecarTests` |
| Fermeture pendant une tâche | Validé par tests : ouverture, rendu, export et tâche bloquée ; 1 s au plus sur un développement de CR3 réel | `editorLifecycleTests`, `taskRunnerTests` |
| Panne disque | Validé par tests : `.ipr` verrouillé signalé et laissé intact, retouche et historique gardés, enregistrement suivant réussi. Disque réellement plein non essayé | `editorHistoryTests`, `editorBatchTests` |
| Fichier source jamais modifié | Validé : empreintes des 29 RAW avant et après, octets des photos dans les tests | JSON de parité, `editorHistoryTests`, `editorLifecycleTests` |
| Actif manquant | Non applicable : aucun actif n'existe encore | À écrire avec `.ipr-data` |

Limites de la parité : elle compare les serveurs de rendu, à une ou deux valeurs
par famille de réglages, sur CR2 et CR3 ; ni le chemin de l'aperçu dans
l'application, ni le DNG (absent de la racine de base).

Prévu par l'[ADR-0021](../decisions/ADR-0021-socle-edition-beta.md), non implémenté
et repris par le premier lot qui en a besoin :

- `.ipr-data`, cache de détection (plafond, invalidation, perte du dossier) et test
  d'actif manquant : B2 et B5 ;
- opérations ordonnées et références d'actifs dans la recette, espaces de
  coordonnées, transformations inverses et place de la géométrie dans le rendu : B1 ;
- cartes de valeurs locales dans la chaîne de rendu : B2 ;
- recette multi-source et dossier tampon : B7 à B9 ;
- budget VRAM : B4.

Le contrat d'exécution des tâches, la recette CBOR et l'historique sont donc en
place ; les contrats propres aux panneaux restent à écrire avec eux. Limite connue
de l'interface : un curseur déplacé aux flèches du clavier crée une étape par appui.

La construction finale a été acceptée par l'utilisateur le 2 novembre 2026.

## Anciennes recettes et changement d'heure (3 décembre 2026)

### Défaut corrigé : des réglages perdus au changement d'heure

IPR rattachait un `.ipr` à sa photo par sa taille et sa date, à la milliseconde. Sept recettes réelles
étaient ignorées alors que leur photo n'avait pas changé : sa date avait glissé d'exactement une heure au
passage à l'heure d'hiver. Les cartes mémoire et beaucoup de disques USB enregistrent l'heure locale, et la
même date se lit alors décalée. La photo s'ouvrait sans ses réglages, et l'enregistrement suivant les
effaçait.

La règle est maintenant la suivante (`Sidecar::read`) :

| Photo | Ce qui doit correspondre |
| --- | --- |
| CR2 et CR3 | La taille. Ces fichiers sont compressés : deux photos n'ont pas la même. Une copie peut changer leur date. |
| Autre fichier (TIFF, JPEG, DNG, autre RAW) | La taille, et la date à un décalage d'horloge près : un multiple d'un quart d'heure, 26 heures au plus, à 2 secondes près. |

Les autres RAW restent liés à leur date, car certains constructeurs écrivent des fichiers non compressés, tous
de la même taille. Cette limite vient de la relecture de Codex. Une empreinte du contenu dans le compagnon serait
plus sûre encore ; elle demanderait un nouveau format et n'est pas faite.

Une image exportée de nouveau sous le même nom ne reprend donc pas les anciens réglages. Une recette d'un
format plus récent reste protégée, décalage compris.

### Recettes relues

- **149 `.ipr` réels**, tous convertis et relus à l'identique, fichiers d'origine intacts : 112 du corpus de
  test et 37 de photos personnelles. Ils couvrent les versions 4, 5, 6, 8 et 9, et les formats 10 à 17
  présents. Les 19 recettes sans photo sont essayées sur un fichier de la taille et de la date
  qu'elles enregistrent.
- **Versions 7 et 8** : deux fichiers écrits par le code de leur époque (`5004e4c` et `8081a25`) servent de
  témoins à `sidecarTests`.
- **Versions 1 à 3** : aucun fichier réel n'existe. Le premier commit du projet (5 octobre 2026) écrivait déjà
  la version 4. Leur lecture reste en place, sans nouvel essai.

Le rendu d'une recette convertie n'est pas comparé à celui de l'ancienne version d'IPR.

Preuve : [corpus de test](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/raw/b0-sidecar-conversion-v002-20261203T191042Z.json). Le détail des 37 photos personnelles n'est pas publié ;
le même outil, `iprSidecarAudit`, donne « 37 converties » sur leur dossier.

## B0.5 — Passage en bêta (2 novembre 2026)

L'utilisateur ouvre la bêta à la livraison du socle. La version est `v0.2.97-beta` :
mineure 2 pour la première série bêta, compteur de patchs cumulatif depuis
`v0.1.92-alpha` (cinq patchs : tâches, recette CBOR, historique, cartes locales,
vignettes développées). Le compteur continue plutôt que de revenir à zéro, à la
demande de l'utilisateur.

La règle d'origine demandait la validation de tous les réglages avant ce passage.
Restent ouverts, comme limites connues de la bêta :

- parité avec Lightroom : bruit (#14, #6), contraste (#12), exposition (#11),
  température (#10), netteté (#13) ;
- mélangeur de couleurs : #1 à #5, à retrier ;
- export DNG hors Lightroom (#9), paquets macOS (#20), infobulles de l'histogramme (#17) ;
- recettes visuelles du zoom, de la comparaison et des préférences, notées à
  compléter dans la [matrice](https://github.com/KimntexX/IPR/blob/870b0b71a6c05438d5b2d329d7c6021a0fcc553a/docs/validation/matrice-validation.md) ;
- socle : [issue #21](https://github.com/KimntexX/IPR/issues/21).

La première release bêta sur `main` reste à décider à part.
