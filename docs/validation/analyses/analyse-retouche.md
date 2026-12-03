# Analyse — Retouche

Rapport évolutif de la suppression d'objets manuelle (lot B3 de la
[feuille de route bêta](../../architecture/roadmap-beta.md)). Les JSON sous `docs/validation/raw/`
font autorité ; ce rapport les interprète. Suivi des validations partielles :
[issue #28](https://github.com/KimntexX/IPR/issues/28).

État au 5 novembre 2026 : moteur sur `patch_object_removal`, panneau sur `patch_ui_object_removal`,
non fusionnés. Parcours vérifié par l'agent dans la vraie fenêtre, hors écran, sur un CR2. **Version
acceptée par l'utilisateur dans l'application le 5 novembre 2026** ; la grille de cas de la feuille de
route, l'écart entre aperçu et export et la latence propre restent ouverts dans l'issue.

## Ce qui existe

Une retouche est une zone peinte sur le canevas normalisé, comme celle d'un masque. Ce qui la remplit
est recalculé à chaque rendu : **la photo n'est jamais modifiée**, et une retouche peut être masquée,
changée ou retirée à tout moment, dans l'historique et le compagnon `.ipr`.

| Action | Ce qu'elle fait | Source |
| --- | --- | --- |
| **Effacer** | Invente la zone à partir de ce qui l'entoure, avec le moteur de remplissage du panorama | Le voisinage de la zone |
| **Corriger** | Prend la texture d'un autre endroit, ramenée à la lumière des alentours de la zone | Proposée, déplaçable |
| **Tampon** | Copie un autre endroit tel quel | Proposée, déplaçable |

Le premier coup de pinceau d'une correction ou d'un tampon propose la source dont les alentours
ressemblent le plus à ceux de la zone, sans jamais prendre la zone elle-même ni un pixel vide.

La retouche agit sur le canevas, une fois les tons posés : les réglages suivants la traitent comme le
reste de l'image. Sans retouche, la recette ne contient pas de section `retouches`, et ni la clé de
cache ni le rendu ne changent.

Une retouche impossible, zone trop grande ou source hors de l'image, **laisse l'image telle quelle et
le message le dit**, conformément à la feuille de route : avertir plutôt que promettre.

## Mesures sur une vraie photo

`_MG_7607.CR2`, 60D, 5 202 × 3 464 pixels, dans la vraie fenêtre, sur l'aperçu de 2 048 pixels
([JSON](../raw/b3-retouch-audit-v001-20261105T113028Z.json)).

| Geste | Temps total jusqu'à l'image |
| --- | --- |
| Effacer une maison, grande zone | 403 ms |
| Effacer une petite tache | 419 ms |
| Corriger, tampon | 437 et 460 ms |
| Contraste après les retouches | 731 ms, puis 404 ms au retour |
| Saturation après les retouches | 425 ms, puis 206 ms au retour |
| Export TIFF en pleine résolution, quatre retouches | 1,4 s |

Ces temps comprennent l'attente de regroupement des gestes et le rendu de l'aperçu ; ils dépassent la
cible de 250 ms sans que la part de la retouche soit isolée ici. Le ressenti reste à juger.

**Aperçu et export** : la recherche se fait à la même échelle quelle que soit la résolution, pour que
l'export retrouve ce que montre l'aperçu. Dans la zone, ils diffèrent de 11,9 niveaux sur 255 en
moyenne, contre 1,0 ailleurs : la structure est la même, une antenne recopiée tombe au même endroit,
et l'écart vient du détail fin, plus net à l'export. Ils ne sont donc pas identiques.

**Vu à l'œil par l'agent** : le toit et la cheminée disparaissent et la forêt continue, de façon
crédible à l'échelle de l'image. À 100 %, une antenne a été recopiée dans la zone inventée, et la
transition est un peu plus floue. La partie de la maison non peinte reste, évidemment.

## Tests

`retouchTests` : objet retiré sans rien changer hors de la zone, même résultat deux fois, opacité,
aperçu et export comparables, tampon exact, correction ramenée au niveau de la zone, source hors de
l'image, source proposée au bon endroit, pixels vides respectés, zone trop grande refusée, bornes.
`editorRetouchTests` : commandes, historique, réglage après une retouche, sauvegarde, collage qui garde
les retouches de la photo cible, recette avec un genre inconnu refusée, fichier source intact.
`retouchQmlTests` : le panneau dans une fenêtre, avec le vrai éditeur.

## Limites

- **Pas de reconstruction intelligente** : Effacer recopie l'image et ne sait pas ce qu'elle montre.
  Un objet sur une ligne ou une structure ne sera pas prolongé proprement, et de petits objets peuvent
  être recopiés. Le U-Net génératif reste un besoin futur ([issue #27](https://github.com/KimntexX/IPR/issues/27)).
- **Limite de la version livrée avant le correctif du 13 novembre** : la zone
  suivait le canevas, pas la photo. Le correctif local décrit ci-dessous change
  cet ancrage ; sa validation visuelle reste à faire.
- **Pas de clic sur objet** : c'est le lot B6, après la détection B5.
- La portée de l'échantillonnage est la composition courante, une fois les tons posés ; un masque ou
  un autre réglage local peut donc être recopié avec sa source.
- Pas encore essayé sur la grille de validation de la feuille de route : poussières, objets sur
  lignes, contours fins, bord de photo, grandes zones.
- Le rendu n'a été regardé à l'œil que par l'agent, sur une photo.

## 13 novembre 2026 — Suivi géométrique refusé par l’utilisateur

Après la validation du suivi géométrique des masques, l’utilisateur essaye la
suppression d’objet et confirme : « bon, la suppression ne suit pas la géométrie ».
Ce parcours de retouche est donc en défaut, indépendamment de la validation
antérieure de la qualité de suppression. Aucune photo précise, valeur de
transformation ou durée n’est attribuée à ce retour.

Le contrat actuel le confirme : `Retouch::Operation` conserve les traits et le
décalage source du tampon/correcteur dans le canevas courant, sans cadre de
création. La projection ajoutée aux masques n’est pas appliquée aux retouches.
La fonction de suppression est déjà intégrée dans `dev` ; les mentions
historiques « non fusionnée » décrivent son état avant livraison.

Correctif à préparer sur le groupe Retouche : attacher cible et source à la
photo, projeter aussi les poignées et les gestes, reprendre les recettes
existantes sans déplacer leur placement initial et garder une seule étape
d’annulation pour une transformation. Le cas Effacer ne suffit pas à qualifier
Tampon et Correcteur : leur source doit suivre la même transformation que la
cible. Préserver les pixels hors de la zone corrigée et comparer aperçu/export.

Inutile de poursuivre la recette complète sur le comportement actuel ; reprendre
rotation, miroir/quart de tour, recadrage, historique, réouverture et export après
le correctif. Aucun code photographique n’est modifié par cette consignation.
La validation reste partielle, suivie par l’[issue #28](https://github.com/KimntexX/IPR/issues/28).

## 13 novembre 2026 — Correctif local du suivi géométrique

Branche `patch_object_removal`, créée depuis `dev` `97841ff` dans un worktree
isolé. Chaque opération conserve sa géométrie de création dans
`Retouch::Operation::frame`. Traits et décalage de la source restent dans ce
cadre ; les transformations suivantes projettent ensemble cible, source,
couverture et poignées. Les gestes du pinceau et de la source passent par la
transformation inverse, déjà utilisée par les masques.

La retouche reste après les tons. Lorsque le cadre diffère de la géométrie
courante, l’image est lue dans le cadre de création et l’opération y est calculée.
Seul le delta RGB de correction est ensuite reprojeté et ajouté à l’image
courante ; le reste de l’image n’est pas remplacé par une copie rééchantillonnée.
Les pixels hors de la couverture projetée restent inchangés. Cette reprojection
peut adoucir le détail corrigé après transformation : ce point reste à juger
visuellement, sans revendiquer une identité de pixels dans la zone interpolée.
La primitive partagée `Geometry::reframe` remplace le helper privé des masques,
sans changer leur calcul. Une source de tampon/correcteur vide est refusée,
plutôt que copiée comme une tache noire.

Le format du compagnon devient **14**. Une opération sans cadre enregistré
reprend la géométrie sauvegardée ; son placement initial est conservé à la
migration. Une ancienne suppression déjà enregistrée avec un décalage ne peut
pas retrouver automatiquement son objet initial et doit être recréée.

### Qualification

Build complet Release MSVC/Qt 6.11.2 et lancement de contrôle réussis, avec le
modèle neuronal et ONNX Runtime conservés. **80 tests natifs et 355 Python**
passent. Le test éditeur est ensuite renforcé et rejoué seul, sans modification
du code de production : après transformation, export PNG identique aux pixels
de l’aperçu sur la fixture de 400 × 300 pixels, réouverture identique, puis
annulation cohérente de la géométrie et de la correction.

Les tests synthétiques couvrent Effacer, Corriger et Tampon sur une cible hors
du centre, en rotation, miroir, quart de tour, perspective et changement
d’aspect. La couleur au centre transformé est comparée à la correction de
référence transformée (tolérance fixée à 0,04 par canal linéaire). Hors de la
zone projetée, l’écart maximal exigé est zéro. Sont également contrôlés :
création après rotation puis remise à zéro, refus d’un cadre non fini,
source indisponible, invalidation de cache, persistance/migration, et
transformation de la poignée source dans le panneau QML.

Preuve canonique : [retouch-geometry-following-v001-20261113T162729Z.json](../raw/retouch-geometry-following-v001-20261113T162729Z.json).
Il ne s’agit pas d’une campagne sur de nouvelles photos RAW ni d’une mesure
de latence IHM. Le guide français et l’ADR sont actualisés à la source, sans
reconstruction du PDF.

### Conclusion au 13 novembre

Le 13 novembre 2026, après le correctif `3ecf58f`, l’utilisateur confirme :
« c'est tout bon pour la suppression, tu peux valider et pousser ».
Le correctif de suppression est donc accepté visuellement et la publication
de `patch_object_removal` est autorisée. Aucun détail de scène ou de valeur
supplémentaire n’est déduit de cet accord ; les cas tampon/correcteur sont
couverts par les tests, sans confirmation utilisateur distincte de chacun.

Le build reste disponible dans `build-patch_object_removal/Release/appIPR.exe`.
Les anciens fichiers déjà décalés ne constituent pas un test de récupération
automatique de leur cible. L’[issue #28](https://github.com/KimntexX/IPR/issues/28)
reste ouverte pour les autres limites, notamment la reconstruction et le détail
aperçu/export sur photo réelle. Cette livraison publie la branche seulement :
pas de fusion dans `dev` ni de tag. La CI de branche est ensuite confirmée verte
sur `1b58797` : [run 43465071052](https://github.com/KimntexX/IPR/actions/runs/43465071052).

## 14 novembre 2026 — Écart aperçu/export avec deux résolutions

L'audit autonome complète le test éditeur à résolution unique du 13 novembre.
Il utilise deux scènes synthétiques déterministes (dégradé et texture), chacune
en 4096 × 2048 pixels, réduite par moyenne surfacique en 2048 × 1024 pour
l'aperçu. Aucun RAW ni TIFF n'est créé. Le moteur de production n'est pas modifié.

Le banc `iprRetouchGeometryAudit`, compilé avec les tests, croise Effacer,
Correcteur et Tampon, cinq géométries (identité, rotation 13°, miroir horizontal,
quart de tour et perspective verticale 20/horizontale −12), et deux cadres de
création (0° et 17°). Les **60 cas** s'appliquent sans refus ; la variation
maximale hors de la couverture projetée de l'aperçu est **zéro** dans chacun.
Les tests existants `retouchTests` et `editorRetouchTests` passent à nouveau.
Le refus d'écraser une preuve existante et l'erreur d'usage du banc sont vérifiés.

### Comparaison et conditions

L'export est réduit à la taille de l'aperçu. Dans une même région (couverture
supérieure à 0,1), trois erreurs absolues moyennes par canal sont conservées :
écart final, écart des entrées sans retouche et écart des deltas de correction.
Ce dernier isole la différence de réponse des deux calculs, sans soustraire
abusivement deux erreurs absolues. Il reste sensible au rééchantillonnage.

| Opération | Écart du delta, médiane des cas | Écart du delta, pire cas | Calcul aperçu, médiane / maximum | Calcul pleine taille, médiane / maximum |
|---|---:|---:|---:|---:|
| Effacer | 0,002023 | 0,004054 | 124,9 / 169,6 ms | 263,4 / 515,7 ms |
| Correcteur | 0,000853 | 0,003422 | 87,6 / 104,5 ms | 467,5 / 586,1 ms |
| Tampon | 0,000868 | 0,003422 | 45,6 / 68,6 ms | 171,9 / 303,5 ms |

Les erreurs sont en **RGB linéaire F32**, moyennées sur les trois canaux pour
ce tableau, puis agrégées entre les vingt cas de chaque opération ; ce ne sont
pas des niveaux d'affichage sur 255. Les JSON gardent les canaux et chaque cas.
L'écart des entrées sans retouche atteint 0,001184 dans le pire cas. Le plus
grand écart du delta concerne Effacer sur la scène texturée après rotation 13°,
avec cadre de création à 0°. Aucun seuil de similarité n'est choisi après coup :
l'égalité aperçu/export n'est pas revendiquée dans la zone corrigée.

Les temps mesurent seulement `Retouch::applyOnCanvas`, une fois par cas,
séquentiellement. Ils excluent géométrie initiale, décodage, tons, affichage,
histogramme et entrées/sorties ; ils ne constituent donc pas une latence IHM,
ni une comparaison directe avec les anciennes mesures de geste utilisateur.
La campagne dure 30,0 s. Le pic de mémoire du processus est de **759 Mio**,
allocations conservées par l'allocateur comprises ; ce n'est pas un budget
garanti pour une photo de plus haute résolution. Environ 5,69 Gio sont
disponibles au démarrage du banc.

Preuve canonique :
[retouch-preview-export-v001-20261114T122340Z.json](../raw/retouch-preview-export-v001-20261114T122340Z.json).
Le JSON déclare le commit photographique `1b58797`, le travail local du banc,
les empreintes du source et de l'exécutable, la fixture et les limites.
Reproduction depuis la racine du worktree, avec les DLL du build disponibles :

```powershell
cmake --build build-patch_object_removal --config Release --target iprRetouchGeometryAudit --parallel 2
./build-patch_object_removal/Release/iprRetouchGeometryAudit.exe docs/validation/raw/retouch-preview-export-vNNN-HORODATAGE.json
```

### Conclusion actuelle

Le suivi géométrique conserve la zone corrigée dans ces cas synthétiques et
n'ajoute pas de modification hors de sa couverture dans l'aperçu. La différence
de détail entre résolutions reste mesurable, particulièrement pour Effacer ;
ce banc ne permet pas de conclure à son acceptabilité visuelle sur une photo.
Le prochain contrôle utile reste Tampon et Correcteur sur photo réelle : cible,
source, poignées, rotation, historique, réouverture et export à zoom comparable.
La suppression reste acceptée par l'utilisateur ; les autres réserves de
l'[issue #28](https://github.com/KimntexX/IPR/issues/28) restent ouvertes.
Aucun changement de rendu supplémentaire, fusion, tag ni publication n'est
effectué pour cette mesure autonome.

## 15 novembre 2026 — Parcours guidé du tampon et du correcteur

L'utilisateur signale ne pas parvenir à utiliser le Tampon après la sélection
de la zone. Le mode « Déplacer la source » ne capturait que sa petite poignée,
désactivait le pinceau et ne rendait pas explicite le retour à la peinture.
La validation visuelle du Tampon et du Correcteur reste donc ouverte.

Après intégration de `dev` `99748a5` dans `patch_object_removal`, le parcours QML
devient : peindre la cible, puis cliquer sur l'endroit à copier. Le premier trait
du Tampon ou du Correcteur ouvre automatiquement ce choix. Un clic dans la
photo ou un glissement de la poignée applique la source au relâchement et rend
le pinceau disponible. Un clic dans les marges ne choisit aucune source.
Le calcul photographique et le format de recette ne sont pas modifiés par
ce changement d'interaction.

Les deux repères « Cible » et « Source », reliés par un trait, restent visibles
pendant l'édition. « Choisir la source » rouvre son choix ; « Peindre la cible »
reprend le pinceau en conservant la source proposée. « Terminer » retire les
repères et libère la navigation, sans supprimer la retouche : sa ligne permet
de la sélectionner à nouveau. Le guide utilisateur français décrit ce parcours.

### Qualification et état courant

Build Release MSVC/Qt 6.11.2 réussi et lancement `--smoke-test` terminé avec
le code 0. Les **quatre suites ciblées** passent : `retouchTests`,
`editorRetouchTests`, `retouchQmlTests` et `masksQmlTests`.
Le test QML envoie de vrais événements de souris au composant de superposition :
clic dans les marges refusé, choix loin de la poignée accepté, aucun trait
supplémentaire créé, retour au pinceau et annulation/rétablissement de la source.
Sont aussi contrôlés le cadre après rotation, la sortie explicite de l'outil,
la conservation de la correction et le parcours du Correcteur.

Preuve canonique :
[retouch-guided-source-v001-20261115T171542Z.json](../raw/retouch-guided-source-v001-20261115T171542Z.json).
Ces contrôles hors écran sur une image PNG synthétique ne constituent pas une
acceptation ergonomique de l'utilisateur. La campagne numérique à deux
résolutions du 14 novembre reste datée de son moteur, sans être présentée comme
rejouée après l'intégration de `dev`.

Contrôle proposé à ce stade : utiliser le nouveau build de `patch_object_removal` sur une
photo réelle, avec Tampon puis Correcteur, avant de reprendre la validation
cible/source après géométrie, réouverture et export. L'[issue #28](https://github.com/KimntexX/IPR/issues/28)
reste ouverte ; aucune publication, fusion vers `dev` ni création de tag n'est
effectuée pour cette correction locale.

### Retour utilisateur du 15 novembre — Tampon fonctionnel et ancré

Après le parcours guidé du commit `2ece40a`, l'utilisateur confirme :
« ok, il faudra qu'on améliore cela mais le tampon marche et est bien ancré
dans la géométrie ».

Le fonctionnement du Tampon et son ancrage géométrique sont donc acceptés
visuellement. L'ergonomie reste à améliorer ; ce retour ne clôt pas cette
réserve. Il ne précise ni la scène ni les transformations testées et ne vaut
pas confirmation distincte de l'export, de la réouverture ou du Correcteur.
La suppression conserve son accord précédent. Le prochain contrôle distinct
porte sur le Correcteur et sa source après transformation, puis sur les
parcours de persistance/export qui ne sont pas explicitement confirmés.
L'[issue #28](https://github.com/KimntexX/IPR/issues/28) reste ouverte pour ces
limites. Cet accord n'ajoute aucune autorisation de publication ou de fusion.

### Retour utilisateur du 15 novembre — Correcteur approuvé

L'utilisateur confirme ensuite : « j'approuve aussi le correcteur ».
Le Correcteur rejoint donc la suppression et le Tampon parmi les outils
acceptés visuellement dans l'état présenté. Aucun détail de scène ou de
transformation supplémentaire n'est déduit de cet accord.

L'amélioration ergonomique demandée pour le parcours de retouche reste ouverte,
ainsi que les réserves de reconstruction, de détail aperçu/export et de latence.
Les contrôles automatisés de persistance et d'export restent acquis ; ce retour
n'ajoute pas de description d'une vérification manuelle distincte de ces parcours.
L'[issue #28](https://github.com/KimntexX/IPR/issues/28) reste ouverte pour les
limites du groupe. Cette consignation ne publie ni ne fusionne la branche.

### Retour utilisateur du 15 novembre — Parcours transversaux acceptés

Après proposition des quatre contrôles transversaux, l'utilisateur confirme :
« ok, j'ai tout check et tout est bon ». Cet accord couvre la sauvegarde et
réouverture des retouches, l'annulation/rétablissement des retouches et de la
géométrie, la comparaison visuelle de l'export avec le rendu IPR, et la
combinaison retouches/masques après rotation et recadrage.

Ces parcours sont donc acceptés à l'usage sur les photos vérifiées par
l'utilisateur. Les fichiers, boîtiers et valeurs exactes ne sont pas précisés ;
aucune identité numérique aperçu/export ni généralisation à tous les contenus
n'est déduite de cet accord. Les différences mesurées le 14 novembre restent
des observations numériques historiques, sans bloquer cette acceptation visuelle.

Le lot de suivi géométrique et de parcours des trois outils de retouche est
validé visuellement. L'amélioration ergonomique reste demandée ; les limites
de reconstruction et la qualification plus large des performances demeurent
suivies par l'[issue #28](https://github.com/KimntexX/IPR/issues/28).
La prochaine validation proposée porte sur le zoom pleine résolution et la
comparaison avant/après. Aucune publication, fusion vers `dev` ni création de
tag n'est effectuée par cette consignation.

## 28 novembre 2026 — Grille B3/B6 pour la retouche assistée

Le banc produit cinq images synthétiques avec une cible connue et des masques
issus du modèle bêta. Le tableau indique l'IoU du masque retenu après un
clic, puis le contrôle à conduire dans IPR dès que B6 est raccordé.

| Cas | IoU au premier clic | Contrôle dans IPR |
| --- | ---: | --- |
| Poussière | 0,835 | Corriger avec une marge faible. Vérifier à 100 % que le grain voisin subsiste. |
| Objet sur une ligne | 0,981 | Effacer et suivre la continuité de la ligne de chaque côté de la zone. |
| Contour fin | 0,859 | Ajouter un clic négatif près de la limite. Vérifier l'absence de halo et de reste visible. |
| Objet au bord de la photo | 0,994 | Effacer près du bord. Rejouer après rotation et recadrage. |
| Grande zone | 0,996 | Contrôler la prévisualisation, l'annulation et le message si la reconstruction échoue. |

Pour chaque cas, comparer la même action manuelle B3 et la sélection au clic
B6. Vérifier que la marge correspond à l'aperçu, qu'une annulation avant
confirmation laisse l'image et la recette intactes, puis sauvegarder et
rouvrir le résultat confirmé. Contrôler le rendu hors masque, la parité
aperçu/export et la réponse si l'actif `.ipr-data` est indisponible.
La sélection synthétique a été mesurée. La reconstruction, la persistance
et la recette croisée en IHM restent à exécuter sur le build B6.
[Preuve des masques et des cinq cibles](../raw/b6-beta-click-v002-20261128T122944Z.json) ·
[Suivi retouche](https://github.com/KimntexX/IPR/issues/28)

## 29 novembre 2026 — Rejeu de la grille sur le moteur livré

Les cinq cas sont rejoués dans `ImageEditor` hors écran, avec le modèle de
`v0.9.153-beta` et la marge par défaut de 0,3 %. Le témoin B3 est un seul
coup de pinceau fixe. Les comptes de pixels mesurent l'étendue du
changement. La marge peut toucher des pixels hors cible et la qualité
visuelle de la reconstruction demande son propre contrôle.

| Cas | Outil | IoU du masque B6 persistant | Pixels changés dans la cible B3 → B6 | Pixels changés hors cible B3 → B6 |
| --- | --- | ---: | ---: | ---: |
| Poussière | Corriger | 0,835 | 81 → 81 | 150 → 17 |
| Objet sur une ligne | Effacer | 0,971 | 3 009 → 3 009 | 6 176 → 373 |
| Contour fin | Corriger | 0,855 | 170 → 0 | 1 240 → 0 |
| Objet au bord | Effacer | 0,994 | 9 050 → 9 050 | 6 996 → 533 |
| Grande zone | Effacer | 0,995 | 0 → 101 559 | 0 → 2 618 |

**Limite reproductible.** Le correcteur B6 sur le long contour fin conserve
l'image intacte avec la source automatique, alors que le masque est présent.
Les recours disponibles sont le déplacement de la source et la reprise
au pinceau. La qualité visuelle des grandes reconstructions et la continuité
des lignes en photographie restent à qualifier.

Les cinq cas passent l'annulation avant validation, la réouverture,
la conservation de l'actif après rotation et le retour à l'aperçu précédent
après annulation de la rotation. L'export PNG est identique à l'aperçu sur
ces petites images. La perte du masque dans `.ipr-data` est signalée et
sa retouche est ignorée.
[Mesures de la grille](../raw/b6-retouch-grid-v001-20261129T124325Z.json) ·
[Suivi Retouche](https://github.com/KimntexX/IPR/issues/28)

## 3 décembre 2026 — L'export d'une zone effacée suit son aperçu

### Cause de l'écart

L'aperçu cherche ses textures sur l'image réduite à 2 048 pixels. L'export cherchait sur une réduction
par un facteur **entier** : 4 pour le R6 Mark III au lieu de 3,4, et 3 pour le 60D au lieu de 2,5. Les
pixels comparés n'étaient pas les mêmes, et la recherche inventait une autre texture.

### Correction

Une image plus grande que l'aperçu refait maintenant la recherche de l'aperçu, sur la même réduction.
Elle ajoute ensuite le détail fin des endroits trouvés, à pleine résolution. Ce détail s'efface quand les
deux endroits ne se ressemblent pas : sans cela, le bord d'un ciel clair laissait des points noirs dans
une zone sombre. L'aperçu, le Correcteur, le Tampon et le remplissage du panorama ne changent pas.

Une poussière trop petite pour l'aperçu est effacée par une recherche à pleine résolution.

### Mesures sur photos

Huit photos en développement neutre, quatre du R6 Mark III et quatre du 60D, avec 24 suppressions
chacune : huit endroits et trois tailles de pinceau. L'export est réduit à la taille de l'aperçu, et
l'écart est mesuré dans la zone, en niveaux d'affichage sur 255.

| Rayon du pinceau (part du grand côté) | R6 III, avant | R6 III, après | 60D, avant | 60D, après |
| --- | ---: | ---: | ---: | ---: |
| 0,4 %, poussière | 1,75 (max. 12,6) | 0,55 (max. 1,8) | 0,84 (max. 17,9) | 0,33 (max. 1,8) |
| 1,5 %, objet | 1,98 (max. 28,4) | 0,57 (max. 1,6) | 0,89 (max. 18,6) | 0,31 (max. 1,2) |
| 4 %, grande zone | 7,08 (max. 31,1) | 0,59 (max. 1,5) | 2,01 (max. 16,8) | 0,28 (max. 1,1) |

Chaque valeur est la médiane de 32 suppressions, avec le pire cas entre parenthèses. La médiane générale
passe de 1,99 à 0,49 niveau, et le pire cas de 31,1 à 1,84.

- **Détail fin** : dans la zone, il vaut 68 % de celui des alentours, contre 76 % avant. L'export garde la
  douceur de l'aperçu, qui vient de la moyenne de plusieurs textures.
- **Temps** : la retouche seule prend 38 ms à l'aperçu et 174 ms à l'export (médianes), contre 39 et 162 ms.
- **Banc synthétique** : avec géométrie, l'écart médian d'Effacer passe de 0,0020 à 0,0009 en RGB linéaire.
  Les 60 cas gardent une variation nulle hors de la zone. Correcteur et Tampon donnent les mêmes valeurs.

L'agent a regardé des zones à 100 % sur trois photos : l'export montre la même texture que l'aperçu.
La qualité de ce qui est inventé ne change pas : une grande zone sur une structure reste imparfaite.

Le test `theExportFollowsThePreview` reproduit l'écart au rapport d'un boîtier. Il échoue sur l'ancien
code (0,007 et 0,016 pour une limite de 0,004) et passe sur le nouveau (0,002).

Preuves : [photos](../raw/retouch-preview-export-photos-v001-20261203T185709Z.json) et
[banc synthétique](../raw/retouch-preview-export-v002-20261203T185709Z.json). Les valeurs « avant » viennent du même
banc, sur le moteur de `dev` `bf48c7d`, sans preuve versionnée. La mesure sur photos se refait ainsi :

```powershell
./build/Release/iprRetouchGeometryAudit.exe photos <preuve.json> <RAW...>
```

Reste ouvert dans l'[issue #28](https://github.com/KimntexX/IPR/issues/28) : la qualité des grandes
reconstructions, les objets sur des lignes et les contours fins.

## 3 décembre 2026 — Grille B3/B6 sur fonds photographiques et contour au bord

Motorisation évaluée au commit `8bfd6ac`. La grille reprend poussière,
objet sur une ligne, contour fin, objet au bord et grande zone. Les
fonds sont des crops 768 × 768 de deux TIFF neutres associés aux RAW
`IMG_3135.CR2` (EOS 60D) et `6V1A9539.CR3` (EOS R6 Mark III).
Des cibles de forme connue sont ajoutées sur ces fonds pour connaître
la cible et le fond à restaurer. Le témoin de continuité est une ligne
dessinée sous l'objet occultant. Les TIFF et RAW d'origine sont
identifiés par empreinte. Les crops mesurent le parcours d'édition
et l'export PNG sous la limite d'aperçu. Le comportement en pleine
résolution est observé séparément sur les RAW.

| Cas | IoU 60D / R6 III | Erreur moyenne dans la cible après B6, 60D / R6 III |
| --- | ---: | ---: |
| Poussière | 0,892 / 0,892 | 7,38 / 8,89 |
| Objet sur une ligne | 0,971 / 0,976 | 20,87 / 10,14 |
| Contour fin | 0,921 / 0,917 | 15,85 / 9,28 |
| Objet au bord | 0,990 / 0,989 | 7,63 / 8,30 |
| Grande zone | 0,994 / 0,995 | 13,89 / 9,51 |

L'erreur compare la reconstruction au fond propre, en niveaux RGB
sur 255. Elle ne s'interprète pas comme un écart aperçu/export. Avec le
modèle bêta épinglé, le Correcteur change les 1 861 pixels de chaque
contour fin. Le témoin à un seul coup de pinceau en change 777. Le
nombre de pixels modifiés traduit la portée du masque. Il ne valide
pas la reconstruction de chaque texture.

Les dix parcours retrouvent le même aperçu à l'export, le même
résultat après réouverture et après annulation d'une rotation de 15°,
et signalent l'absence de l'actif. La proposition sans confirmation
et l'annulation restent sans effet. Une IoU élevée ne suffit pas
pour garantir la continuité d'une ligne. En particulier, le P95 de
l'erreur dans la zone de l'objet sur ligne du 60D atteint 88 niveaux.
Les grandes zones conservent une erreur moyenne de 9,51 à 13,89
niveaux. Ces reconstructions restent ouvertes dans #28.
[Grille photographique](../raw/b6-retouch-grid-photos-v001-20261203T192155Z.json)

Le contrôle complémentaire lance 24 suppressions par RAW, sans
modèle, en plein format. Les 48 suppressions sont exécutées sans
refus. L'écart moyen aperçu/export dans la zone, après réduction
de l'export par aire, a pour médiane 0,82 et 0,54 niveau sur 255
(60D et R6 III), avec des maxima de 1,16 et 0,71. Cette vérification
porte sur des zones simples en développement neutre. Elle ne
qualifie pas les grandes reconstructions ni un trait d'un pixel
au bord, traité par le test ci-dessous.
[Contrôle des RAW](../raw/retouch-preview-export-photo-control-v001-20261203T192155Z.json)

Le rejeu des 60 cas géométriques préexistants, dont 30 avec un cadre
de création tourné de 17°, passe sans modification hors zone dans
l'aperçu. Ces cas placent la cible dans l'image. Le cas au bord
ci-dessous complète cette couverture.
[Rejeu géométrique](../raw/retouch-geometry-replay-v001-20261203T192420Z.json)

### Défaut reproduit au ras du bord

Une image 6 144 × 1 536 contient une grande composante et un détail
d'un pixel près du bord droit, dans le même masque et sans marge.
La couverture du détail est de 100 % à pleine définition et nulle
au proxy 2 048 × 512. Effacer retire bien la grande composante et
renvoie zéro échec. Le détail reste intact, avec un rouge linéaire
de 0,9 avant et après. Dans `Retouch.cpp`, la boîte du proxy définit
la seule zone traitée et mélangée à l'image finale lorsqu'une
composante quelconque reste visible au proxy. Le repli à pleine
définition s'applique si la boîte du proxy est entièrement vide.
Un masque disjoint ou un contour fin peut donc être effacé
partiellement en export. [Preuve du cas limite](../raw/retouch-sparse-edge-v001-20261203T191811Z.json)

### Corrections après la relecture

- **Partie oubliée à l'export : corrigé.** Les parties d'une zone qui tombent entre les pixels de l'aperçu,
  comme un point ou un fil d'un pixel, sont cherchées séparément à pleine résolution. Sur le cas reproduit
  ci-dessus, le détail passe de 0,90 à 0,18, la valeur du fond
  ([preuve](../raw/retouch-sparse-edge-v002-20261203T194512Z.json)). Les suppressions sur photos gardent les mêmes écarts
  qu'avant cette correction ([preuve](../raw/retouch-preview-export-photos-v002-20261203T194512Z.json)).
- **Objet noir laissé en place : corrigé.** Un pixel exactement noir était pris pour un pixel vide. Un texte noir
  sur un JPEG ne s'effaçait donc pas. Les pixels sans photo sont maintenant reconnus par la transparence de
  l'image source et par la portée du cadre de création. Sur six RAW, avec les noirs à 0, −50 et −100, aucun
  pixel n'est exactement noir après les tons : ce défaut touchait surtout les images déjà développées.
- **Reste visible au ras d'un masque sans marge** : les pixels de l'aperçu à cheval sur le bord de l'objet en
  gardent une partie, à l'aperçu comme à l'export. La marge par défaut d'une sélection d'objet (0,3 % du grand
  côté) les couvre.

Les tests `whatThePreviewMissesIsRemovedToo` et `emptyZonesAreRespected` couvrent ces cas.
