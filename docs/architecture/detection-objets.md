# B5 — préparation de la détection de formes et d'objets

État au 21 novembre 2026. D1 est intégré. Les essais de segmentation au clic
constituent les références historiques du banc. Le
[plan d'action du détourage guidé](#plan-daction-du-détourage-guidé--21-novembre-2026)
définit la priorité actuelle de B5 sur `patch_detection`.
Ce document précise le [lot B5 de la feuille de route](roadmap-beta.md#8-b5--réseaux-de-détection-des-formes-et-des-objets).

## 1. Ce que B5 doit apporter à l'utilisateur

Le parcours de masquage commence par un tracé ou un coup de pinceau sur la
photo. IPR en propose une découpe précise au sein du panneau Masques. Les
autres usages s'inscrivent dans l'ordre suivant.

| Geste | Sert à | Dépend d'un réseau ? |
| --- | --- | --- |
| **Tracer ou peindre approximativement une zone, puis affiner sa découpe** | Masques (B2), Retouche (B3), suppression assistée (B6) | Méthode classique et CNN à comparer |
| **Redresser d'après les lignes de l'image** | Géométrie (B1), proposition de rotation et de perspective | D1 livré par méthode classique |
| **Choisir un préfiltre ou un objet détecté** | Ciel, arrière-plan, humains, animaux | Après stabilisation du détourage guidé |

La sélection par texte viendra après ces étapes, selon le calendrier déjà
retenu pour l'après-version stable.

Règle commune : une détection ne modifie jamais le rendu. Elle propose, l'utilisateur confirme et
corrige, et le résultat est un masque ordinaire, éditable et enregistré dans la recette.

## 2. Découpage proposé

| Palier | Contenu | Critère de passage |
| --- | --- | --- |
| D0 | Corpus, annotations, plans gelés, licences lues à la source | Manifeste figé, droits écrits. **Licences de code lues, poids en partie** |
| D1 | Lignes par méthode classique, sans réseau | Moteur et panneau intégrés ; [résultats et limites](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/analyses/analyse-detection.md) |
| D2 | Banc Python de détourage guidé, après les essais historiques au clic | Guides et références figés, amélioration mesurée en pixels natifs, revue par famille |
| D3 | Moteur C++ pour le détourage guidé | Parité auteur/ONNX si réseau retenu, coordonnées exactes après géométrie, annulation, mémoire bornée. **Moteur ONNX fait** (`ObjectSegmenter`, 18 novembre) ; invite tirée du geste en parité exacte avec le banc (`GesturePrompt`, 27 novembre) |
| D4 | Tracé, pinceau et masque affiné dans l'interface et la recette | Enregistrement, réouverture du masque sans recalcul et retouche manuelle. **Recette** : formes `polygon`, `rasterCorrection` et `object` (actif `.ipr-data`), format 16 ; **service de modèle** et préférence (27 novembre) ; raccordement du modèle dans l'éditeur en cours |
| D5 | Détection automatique et préfiltres | D4 stabilisé et protocole propre à la détection |

D1 précède le détourage neuronal. Les gradients, le regroupement de segments
et les points de fuite utilisent les noyaux de la
[couche image d'IPR](roadmap-couche-image-sans-opencv.md).

## 3. Modèles étudiés pour les premiers essais au clic

| Candidat | Rôle | Taille annoncée | Licence annoncée |
| --- | --- | --- | --- |
| MobileSAM | Segmentation au clic, léger | environ 40 Mo | Code Apache-2.0, poids non établis |
| SAM 2.1 tiny | Même usage, plus lourd | Fichier officiel reçu : 148,78 Mio | Code et poids déclarés Apache-2.0 ; téléchargement autorisé le 15 novembre |
| EfficientSAM | Autre compromis | à relever | Code Apache-2.0, poids non établis |

Tailles relevées dans un [tableau comparatif d'Ultralytics](https://docs.ultralytics.com/models/mobile-sam), de
seconde main. Un [paquet ONNX communautaire](https://huggingface.co/Heliosoph/sam-onnx) annonce un fonctionnement
quasi temps réel sur CPU : **à mesurer chez nous**. Licences [lues à la source](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/analyses/analyse-detection.md#d0--licences-lues-à-la-source)
le 5 novembre 2026, sans téléchargement de poids.

Pour la détection reportée : les modèles YOLO d'Ultralytics sont annoncés sous AGPL-3.0, celle d'IPR, ce qui
ne les exclut pas ; RT-DETR est annoncé sous Apache-2.0. Une éventuelle extension des conditions aux poids
entraînés reste à clarifier à la source, de même que les droits du corpus d'entraînement (COCO) : je n'ai pas
trouvé de réponse fiable.

**Forme de ces modèles :** un encodeur lourd analyse l'image une fois, puis un décodeur léger répond à chaque
clic. C'est ce qui rend le geste possible : l'analyse peut prendre plusieurs secondes en tâche de fond, le clic
doit rester sous la cible de 250 ms.

## 4. Socle à mettre en commun

- **Exécution :** réutiliser ONNX Runtime déjà livré pour B4 (DirectML et CPU).
  Le banc D2 utilise PyTorch CPU, séparément de la production ; ce n'est pas un
  second moteur livré dans IPR. D3 doit qualifier ses propres adaptateurs et exports.
- **Tâches, mémoire, annulation :** `TaskRunner`, contrôleur mémoire. Une analyse se réserve comme un rendu.
- **GPU :** facultatif ici aussi. Le fonctionnement sur CPU doit rester utilisable, comme pour l'idée de
  comportement adaptatif de l'[issue #22](https://github.com/KimntexX/IPR/issues/22).

## 5. Contrats à définir avec le moteur

**Le masque dans la recette.** Aujourd'hui, un masque est vectoriel et se recalcule à toute résolution. Un
masque de modèle est un champ de pixels. Deux possibilités :

| Option | Avantage | Inconvénient |
| --- | --- | --- |
| Polygones simplifiés dans la recette | Pas de fichier associé, se rouvre sans modèle, reste éditable | Perd les bords fins, cheveux et feuillage |
| Carte de pixels dans un actif associé | Fidèle au modèle | Introduit les actifs `.ipr-data`, prévus mais pas encore réalisés ([issue #21](https://github.com/KimntexX/IPR/issues/21)) |

**Je recommande de commencer par l'actif associé**, parce qu'un bord fin est tout l'intérêt d'un modèle, et
parce que B5 et B6 en auront besoin de toute façon. Il faudra alors un comportement défini si l'actif manque :
signaler et ignorer la forme, sans casser la recette.

**Les coordonnées.** La cible D3 peut analyser un aperçu pour le contexte et
utilise les pixels natifs pour l'affinage. Le guide et le masque doivent suivre
la **photo**, avec une transformation explicite entre affichage et source.
Les formes manuelles et les retouches disposent désormais de leur repère de
création ; les corrections de suivi de novembre ne sont plus un travail absent.
Le champ de pixels neuronal doit respecter ce contrat, y compris après recadrage.
Le banc D2 commence sur des JPEG orientés/convertis sRGB, ce qui ne qualifie pas
encore une entrée neutre du pipeline IPR.

**Le cache.** Le résultat de l'encodeur dépend de la source, pas des réglages. Une clé par empreinte de
source, un plafond, et une perte sans conséquence : il se recalcule.

## 6. Validation

Le [protocole B5](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/protocols/protocole-detection.md) conserve les
conditions des premiers essais. Le [rapport](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/analyses/analyse-detection.md)
trace les campagnes dans l'ordre chronologique et les JSON font foi pour les
mesures. Les essais au clic restent disponibles comme références historiques.
Le nouveau banc compare les méthodes d'affinage à partir d'un guide dessiné.

Gardée séparée de la qualité de reconstruction de B3, comme le demande la feuille de route.

- **Corpus :** les photos de l'utilisateur, séparées par séance et par boîtier, jamais des recadrages d'une
  même rafale. Prévoir environ cent objets avec l'[annotateur manuel de banc](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/tools/annotateur-segmentation.md) pour le comparatif D2, répartis en classes de
  difficulté : objet net sur fond simple, feuillage et cheveux, objet fin, occlusion, faible lumière, bruit.
- Mesurer le recouvrement et la qualité de bord en pixels natifs, par famille
  et type de guide. Pour les lignes, conserver l'erreur d'angle. Mesurer la
  durée de la proposition et la mémoire utilisée.
- Comparer au guide brut et à un affinage classique avec les mêmes entrées.
- **Abstention :** définir avant les données finales quand le système refuse de proposer.

## 7. Ce qu'il me faut de l'utilisateur

1. Le périmètre initial au clic du 5 novembre a été remplacé le 21 novembre par le détourage guidé au tracé ou au pinceau.
2. **Annotation :** outil local prêt le 15 novembre ; commencer par cinq objets
   de développement pour sa prise en main, puis constituer environ cent objets.
   Cette quantité vise le comparatif D2, pas la suffisance d'un entraînement depuis zéro.
3. **Pour finir D1 :** des photos de bâtiments, façades et intérieurs, prises en contre-plongée, et un avis sur les
   propositions une fois raccordées à l'interface.

## 8. Corpus du futur modèle — décision du 16 novembre 2026

Le [plan du 21 novembre](#plan-daction-du-détourage-guidé--21-novembre-2026)
précise le geste interactif et prend la suite de cette décision.

L'utilisateur précise la cible : apprendre d'abord à **délimiter la zone
désignée**, puis associer les zones à des objets inertes ou vivants. Deux
parcours IHM sont retenus : préfiltres **ciel, arrière-plan, humains, animaux**
et sélection interactive. La sélection par texte est reportée après la
version stable. Cela prépare une évolution au-delà du seul clic exploratoire
D2 ; ce n'est pas une livraison de reconnaissance automatique en production.

SAM 2 reste un assistant de préparation et un témoin, sans décision d'en faire
le moteur final. Les propositions corrigées et relues par une personne sont
distinguées des références manuelles et des prédictions brutes. L'architecture
et les poids initiaux du futur modèle restent à choisir ; préparer ce corpus
ne signifie pas qu'un apprentissage depuis zéro sera suffisant à cette échelle.

Le [guide détaillé du corpus](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/tools/constituer-corpus-segmentation.md)
définit les prises, intentions, catégories, masques, zones incertaines,
relectures et inventaires par photo. Le prototype utilise les coordonnées de
la source orientée et conserve des révisions immuables. Les brouillons et
les corrigés non relus sont exclus de l'export d'apprentissage.

### Données et frontières des tâches

- **Segmentation désignée** : un masque relu par instance, intention et clics.
  La catégorie peut être encore inconnue. Le 0 signifie extérieur à cet objet,
  pas absence de toutes les autres catégories.
- **Reconnaissance / détection** : catégorie et boîte calculée sur le masque
  visible. Une catégorie n'est dite exhaustive que si l'utilisateur confirme
  avoir annoté toutes ses instances ou vérifié son absence dans toute la photo.
  L'inventaire est invalidé par toute nouvelle révision d'un objet de cette photo.
- **Régions sémantiques** : ciel, eau, sol et végétation identifiés ; les régions
  non annotées ne sont pas automatiquement du fond. Pas de carte complète
  fabriquée en comblant les zones manquantes.
- **Arrière-plan** : relatif à l'union des sujets principaux désignés, avec
  exclusion de l'incertain ; ce n'est pas une catégorie universelle. Le prototype
  conserve les identifiants nécessaires, sans calculer encore un masque de
  fond ni sélectionner automatiquement le sujet principal.

### Taille et indépendance

Estimation de travail, sans garantie statistique : prise en main sur 12 à 20
photos et 25 à 40 masques, puis premier banc de **120 photos / au moins 240
masques relus**, idéalement 300 à 360. Viser approximativement 80 / 20 / 20
photos en apprentissage / validation / test et au moins 24 groupes, sans
casser une séance pour obtenir des effectifs exacts. Des milliers d'objets et
une diversité plus large pourront être nécessaires pour un modèle généraliste.
L'ancienne cible d'une centaine d'objets concernait le comparatif D2, pas cette
qualification d'apprentissage.

Le catalogue initial proposé contient 95 photos et 48 groupes : 55 / 20 / 20,
avec 69 images du 60D, 24 du R6 Mark III et 2 du R7. Les groupes déjà exposés
aux essais sont en apprentissage ; l'ancienne réserve devient le test final.
L'importation de propositions SAM sur ce test est refusée. Répartition,
quasi-doublons et groupes de scènes photographiées à plusieurs dates restent
à auditer avant entraînement. Le prototype ne proclame pas le banc qualifié.

### Ce qui n'est pas encore livré

La préparation ne choisit pas le futur modèle, n'entraîne aucun réseau et ne
qualifie pas ONNX, les préfiltres ni la persistance des masques dans les
recettes IPR. Le cadre de guidage et le raffinement par réinjection des sorties
intermédiaires du masque choisi sont disponibles dans l'assistant ; leurs gains
restent à mesurer. Le réencodage local reste une piste. La correction manuelle
pleine définition permet de préparer les références indépendamment de ces
améliorations. Les gains de l'assistant seront mesurés séparément des annotations.


## Préparation du premier modèle propre — 18 novembre 2026

La cible confirmée par l’utilisateur est d’abord un découpage fidèle de la zone
désignée, puis l’association de ces formes à des catégories. Les futurs gestes
IHM seront la sélection au clic et les préfiltres ciel, arrière-plan, humain et
animaux. La sélection par texte attendra la version stable. Le report des classes
proposé au début de ce document concerne le premier incrément, pas l’abandon de
cette cible. SAM reste un outil d’exploration et de proposition ; son emploi ici
ne décide ni du futur modèle propre ni d’une dépendance de production B5.

### Contrat à préparer avant l’apprentissage

1. Conserver le RGB orienté et son profil déclaré, les masques natifs relus et
   leurs empreintes. Un masque désigne un objet visible : 255 inclus, 0 extérieur
   à cet objet, 128 incertain ignoré. Ne pas inventer les parties occultées.
2. Utiliser un encodeur d’image indépendant des clics, réutilisable tant que la
   photo de référence ne change pas ; un encodeur de guides puis un décodeur
   léger produisent le masque à chaque clic. Un U-Net concaténant les guides à
   l’entrée de tout l’encodeur obligerait à le recalculer à chaque interaction.
   Le choix concret de l’architecture et sa taille restent à comparer après
   disponibilité de données indépendantes ; aucun nombre de paramètres n’est
   présenté comme qualifié aujourd’hui.
3. Entraîner d’abord la segmentation d’instance désignée, sans lui demander la
   catégorie. Prévoir des sorties multiples ou une correction guidée pour les
   intentions ambiguës : personne entière, vêtement, prise ou volume voisin.
   La confiance du modèle n’est pas une probabilité calibrée de correction.
4. Préparer une perte par pixel de type entropie croisée et recouvrement souple
   de type Dice, en excluant les pixels 128. Choix des pondérations, politique
   d’échantillonnage des petits objets et traitement des contours à fixer avant
   le premier essai comparatif ; ne pas multiplier leurs essais sur 9440.
   Les guides d’apprentissage pourront être simulés dans les masques relus,
   tandis que la validation gardera des clics définis indépendamment des erreurs
   observées. Un recadrage issu de la vérité ne doit pas entrer dans l’inférence
   réelle : si un raffinement local est testé, son cadre vient de l’utilisateur
   ou d’une proposition, avec coût et erreurs conservés.
5. Les photographies, augmentations et découpes d’une même prise ou séance
   restent dans leur partition. Le chargeur lit les seuls masques relus des
   partitions autorisées ; validation hors optimisation, test final fermé.
   Refuser l’apprentissage exploratoire tant qu’il n’existe pas au moins deux
   groupes train et un groupe validation. Ce garde-fou ne remplace ni la diversité
   requise ni la qualification du banc.
6. Geler avant calculs le manifeste, l’initialisation, les graines, les guides,
   les augmentations, le nombre de pas et le budget mémoire. Sauvegarder modèle,
   optimiseur et progression pour reprise. Comparer aux témoins classiques et au
   SAM figé, sur des mesures par photo et par taille d’objet, contours natifs,
   trous et erreurs d’inclusion. Un apprentissage sur une photo pourrait vérifier
   une boucle technique, mais ne démontrerait aucun gain utile.
7. Vérifier ensuite l’export ONNX et sa concordance numérique, puis utiliser
   l’ONNX Runtime existant d’IPR pour D3 ; aucun second moteur de production.
   Le futur préfiltre par catégorie exige des annotations de catégorie et des
   inventaires distincts. Un fond non annoté n’est pas un exemple négatif de
   personne, d’animal ou de ciel ; l’arrière-plan dépend du sujet désigné.

Le [prévol actuel](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-learning-readiness-v001-20261118T132000Z.json)
refuse l’apprentissage : 32 objets sur une seule prise train, validation vide.
Le [diagnostic](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-reviewed-diagnostic-v001-20261118T132448Z.json)
met notamment en évidence le choix incorrect d’un fragment de personne malgré
une meilleure proposition disponible. La priorité est la diversité des références,
pas un entraînement prolongé sur ces 32 masques. Aucun poids supplémentaire
ne sera téléchargé sans l’autorisation explicite prévue par la feuille de route.


## Candidat convolutif préparé — 18 novembre 2026

Sur demande de l’utilisateur, un premier modèle propre est maintenant codé dans
`tests/prompted_conv_segmenter.py`, paramétré par
`tests/segmentation_model_v001.json`. Il est **initialisé de zéro, non entraîné** :
1 765 969 paramètres, encodeur RGB à quatre niveaux (24/48/96/192 canaux),
décodeur avec connexions aux résolutions de l’encodeur et deux cartes de guidage.
L’encodage ne dépend pas des clics. Les cartes positives/négatives sont gaussiennes
et regroupées par maximum lors de leur réduction pour garder les clics isolés.
La sortie contient les logits d’un masque binaire ; ni classe sémantique,
ni confiance calibrée, ni sorties multiples à ce stade.

Les pixels d’entrée du banc sont du RGB sRGB encodé [0,1], orienté ; ce domaine
ne change pas le moteur photographique de travail d’IPR. La perte provisoire
combine à parts égales entropie croisée binaire et Dice souple ; les pixels 128
ne produisent aucune perte ni gradient. Un lot entièrement incertain est refusé.
Six tests synthétiques couvrent cache réutilisable, effet des guides, gradients,
entrées invalides, pixels incertains et reprise exacte modèle/optimiseur après
un pas technique. Aucun de ces tests n’apprend depuis les photos de l’utilisateur.

La [preuve technique](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-conv-model-preparation-v002-20261118T221616Z.json)
porte sur une entrée synthétique 512×512 en F32/CPU, avec quatre threads.
Elle vérifie l’égalité du chemin direct et du chemin à encodage conservé.
Les durées sont celles d’un seul passage, pas un budget d’inférence qualifié.
Le raffinement local en haute définition n’est pas encore implémenté ; cette
architecture seule ne prouve donc pas un gain sur les petites prises. La forme
du modèle, ses pertes et sa capacité seront jugées sur le pilote indépendant.

Le [lot d’annotation](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-conv-annotation-plan-v002-20261118T221501Z.json)
prépare 27 références supplémentaires sur 12 photos, sans téléchargement de poids.
Le calendrier d’apprentissage, le chargeur final et l’export ONNX ne sont pas
annoncés terminés : ils suivent la réception et l’audit de ces références.
SAM reste le témoin figé. Aucun raccordement de production n’est effectué.


## Réception du lot et état opérationnel — 19 novembre 2026

Le [lot figé](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-conv-pilot-input-v001-20261119T125017Z.json) contient 47 masques train
sur huit prises et 12 validation sur cinq prises/quatre groupes. Le garde-fou
minimal passe ; la qualification reste exploratoire. Les contours humains sont
conservés, y compris les intentions de regroupement explicitement enregistrées.
La segmentation d’instance désignée tolère des catégories inconnues ; les futurs
préfiltres sémantiques demandent encore des catégories et inventaires adaptés.

`tests/conv_segmentation_data.py` prépare images et masques à proportions
conservées, avec padding incertain et sans rectification de clic depuis la vérité.
Il équilibre le tirage par prise. Les entrées passent à 512 pixels ; un raffinement
local à meilleure résolution reste nécessaire à étudier pour les petits détails.
`tests/study_conv_segmentation.py` vérifie maintenant la boucle réelle,
avec budgets mémoire/temps et sauvegarde de l’état. Un
[contrôle de 32 pas](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-conv-smoke-result-v001-20261119T125220Z.json) s’achève sans erreur
technique, mais ses sorties restent mauvaises. Il ne valide pas la qualité du
réseau ni une comparaison avec SAM. Le pilote comparatif plus long et l’export
ONNX restent à préparer ; aucune intégration de ce modèle dans IPR.


## Premier pilote CPU lancé et support CUDA préparé — 19 novembre 2026

Le programme d’étude unique est maintenant `tests/study_conv_segmentation.py`.
L’ancien fichier de contrôle court est renommé ; aucun deuxième entraîneur ni
chemin de compatibilité n’est conservé. Les références historiques des contrôles
courts restent dans Git et leurs preuves immuables.

L’utilisateur demande le premier essai CPU et la préparation GPU en parallèle.
Les deux plans figés prévoient 1 024 pas, graines 1729 et 2718, Adam 0,001,
F32, batch 1, quatre threads, entrée 512, sans augmentation pour ce premier témoin.
Le dernier checkpoint est retenu par convention, sans choix sur validation.
Courbes de validation aux pas 128/256/512/768/1024 et mesure finale train pour
observer l’écart d’apprentissage ; aucune modification des paramètres depuis
ces courbes. Sources figées par empreinte pendant le calcul. Chaque graine a
son budget de 30 minutes et 3 Gio de RAM du processus ; interruption au prochain
contrôle si la RAM globale atteint 92 %. Un drapeau permet l’annulation propre.
La progression mutable reste dans le build, les résultats finaux sont des JSON
canoniques nouveaux. Les deux graines s’exécutent successivement.

L’environnement CPU reste `build-patch_detection/venv`. L’environnement séparé
`build-patch_detection/venv-cuda` reçoit PyTorch 2.9.1+cu128 et ses dépendances,
sans changer les paquets du CPU. Les versions minimales d’étude sont épinglées dans
`tests/segmentation-cuda-requirements.txt`, depuis les
[roues officielles PyTorch](https://pytorch.org/get-started/previous-versions/#v291).
Aucun nouveau poids de réseau n’est téléchargé. Aucun outil CUDA système ni
pilote NVIDIA n’est remplacé. Le programme commun accepte explicitement CPU ou CUDA.

Le [contrôle GPU](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-conv-cuda-qualification-v001-20261119T131134Z.json) teste la RTX 3060 12 Gio,
FP32 avec TF32 désactivé. Sortie maximale CPU/GPU : écart 7,45×10⁻⁸, critère
accepté. Les gradients sont finis mais le critère élémentaire initial échoue :
un biais du dernier décodeur présente environ 4,4×10⁻⁵ d’écart, norme relative
L2 0,00103. Le seuil n’est pas relâché a posteriori. Le
[diagnostic indépendant](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-conv-cuda-gradient-diagnostic-v001-20261119T131339Z.json) en F64 sur
64×96 donne 1,11×10⁻¹⁶ en sortie et 5,55×10⁻¹⁷ sur les gradients. Cela est compatible
avec des différences numériques FP32 ; l’identité des trajectoires CPU et CUDA
n’est pas qualifiée. Le programme doit conserver cette limite dans les futurs
comparatifs, sans annoncer une égalité bit à bit entre matériels.

Un [essai CUDA complet d’un pas](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-conv-cuda-runner-result-v001-20261119T131431Z.json) passe avec
les données réelles, le même code, gradients déterministes acceptés par PyTorch,
et sauvegarde finale. Le support est fonctionnel pour de futurs essais contrôlés ;
il ne valide ni la qualité du modèle ni une concordance stricte des mises à jour
CPU/GPU. Le coût d’un apprentissage GPU complet n’est pas extrapolé du seul temps
de passage avant de disposer d’une mesure adaptée.


## Verdict du premier pilote convolutif — 19 novembre 2026

Le [pilote 2×1 024 pas](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-conv-cpu-pilot-summary-v001-20261119T130701Z.json) est terminé :
aucun checkpoint n’est retenu pour IPR. IoU moyenne par photo sur la validation :
0,364 et 0,092 pour les deux graines, 0,344 pour le témoin combiné, 0,915 pour SAM.
Ce sont cinq photos/quatre groupes, métriques sur grille 512, pas des résultats
généralistes ni une qualification des contours natifs.

Le [diagnostic](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-conv-cpu-pilot-diagnostic-v001-20261119T134647Z.json) identifie une
limite structurelle du prototype : les cartes de clics sont conditionnées localement,
sans information de cible transmise globalement. Le déplacement d’un clic ne
modifie qu’une région locale dans la vérification sur une photo train. La qualité
sur train reste faible et le respect des guides n’est pas garanti. Allonger
l’apprentissage seul ne constitue donc pas la prochaine action retenue.

La prochaine conception conserve l’encodeur réutilisable, mais doit transmettre
une description globale de la cible cliquée et sa position au décodeur, avec
contexte d’image adapté. Les premiers contrôles utiliseront des formes synthétiques
larges et plusieurs objets, pour vérifier la portée et la cohérence du clic avant
une nouvelle évaluation photographique. Ce contrôle artificiel ne remplacera pas
les références naturelles. Prévoir aussi des cycles sans remise pour couvrir
chaque masque train ; le tirage du pilote en a laissé un non vu par graine.
Aucun nouveau modèle n’est encore codé par cette décision d’analyse.


## Conditionnement global implémenté (v002) — 19 novembre 2026

La recommandation est implémentée dans l’unique `PromptedConvSegmenter` courant,
avec **2 178 273 paramètres** (contre 1 765 969 dans le premier pilote historique).
`tests/segmentation_model.json` est la seule configuration active ; les anciennes
implémentations et configurations restent dans l’historique Git, pas dans une
option de compatibilité. Les checkpoints identifient maintenant leur architecture ;
le chargement d’un checkpoint différent est refusé, sans conversion silencieuse.

```mermaid
flowchart TD
    A["RGB et coordonnées"] --> B["Encodeur convolutif et contexte élargi"]
    B --> C["Pyramide réutilisable"]
    D["Guides positifs et négatifs"] --> E["Apparence aux clics, positions et présence"]
    C --> E
    E --> F["Conditionnement global"]
    C --> G["Décodeur de masque"]
    F --> G
    D --> G
    G --> H["Logits du masque"]
```

L’encodeur reste indépendant des clics. Cinq blocs résiduels de convolutions
séparables, dilatations 1/2/4/8/16 au dernier niveau, élargissent son contexte.
Le décodeur reçoit un descripteur global : apparence pondérée autour des guides
aux quatre niveaux, moyenne de contexte image, positions et présence des positifs
et négatifs. Un petit perceptron calcule des gains et biais de canaux, bornés par
0,25×tanh, appliqués sur toute l’image à chaque niveau. Les coordonnées x/y sont
également disponibles. Les guides locaux conservent les détails de position ;
le descripteur global permet d’influencer des régions éloignées.

La perte courante est `0.4 BCE + 0.4 Dice + 0.2 BCE des clics explicites`.
Les pixels 128 restent exclus. Un clic incompatible avec le masque ou dans
l’incertain est refusé. Il s’agit d’un objectif d’apprentissage, pas d’un
remplissage forcé des points dans les prédictions. Un négatif absent produit un
descripteur nul et un indicateur d’absence, sans division par zéro.

Le tirage donne toujours un tour à chaque photo, mais parcourt maintenant ses
objets **sans remise** avant de les mélanger de nouveau. Sur les 1 024 pas du
lot actuel, tous les 47 masques train sont vus et les 32 de 9440 sont tirés
exactement quatre fois par graine, sans transformer cette photo en 32 prises.

Le chargeur prépare des RGB/masques uint8 et développe un seul exemple en
flottants au moment du calcul. Les cartes de guides ne sont plus toutes retenues
en RAM. Le contrôle ponctuel de [concordance](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-global-prompt-input-concordance-v001-20261119T174033Z.json)
vérifie bit à bit RGB, masque et guides sur les 59 références par rapport à la
préparation Git historique ; aucun ancien moteur n’est maintenu ou sélectionnable.
Stockage RGB/masques préparés : environ 59 Mio, hors petit cache RGB source.

Le [contrôle synthétique figé](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-global-prompt-gate-plan-v002-20261119T173119Z.json) et son
[résultat](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-global-prompt-gate-result-v002-20261119T173119Z.json) passent sur les deux graines,
1 024 pas chacune, GPU FP32, sans images naturelles : IoU moyennes 0,992 / 0,981,
rappel des parties éloignées 0,996 / 0,991, tous les clics respectés. Les 80 exemples
représentent 48 scènes, dont 32 paires de cibles sur une même image. Ce contrôle
qualifie une capacité de guidage et ne qualifie ni les objets photographiques,
ni une reconnaissance de classe, ni les contours natifs.

Le [pilote photographique v002](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-global-prompt-photo-summary-v001-20261119T175041Z.json) reste
insuffisant : moyennes par photo de validation **0,116 / 0,158**, contre 0,344
pour le combiné et 0,915 pour SAM. Aucun checkpoint n’est retenu pour IPR.
Les changements sont un ensemble (contexte, conditionnement, coordonnées, perte,
sampler, taux d’apprentissage et matériel) : les scores ne mesurent pas l’effet
isolé d’un seul ajout. Le prochain diagnostic doit vérifier l’ajustement sur
un petit lot train avant une nouvelle recherche de variantes sur la validation.


## Préparation du transfert et de la distillation — 20 novembre 2026

La campagne nocturne confirme un fort écart train/validation. La suite préparée
compare d'abord SAM 2.1 tiny intact à une adaptation des têtes, puis envisage la
distillation vers le CNN courant. Le [plan figé](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-transfer-preparation-plan-v001-20261120T092313Z.json)
ne remplace ni le modèle de production ni les annotations. Aucune traduction ni
modification du worktree moteur de Claude n'est réalisée ici.

La [faisabilité GPU](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-sam-transfer-feasibility-v001-20261120T091646Z.json) charge les poids
locaux : 38 962 498 paramètres au total, dont 4 221 329 dégélés dans
`sam_prompt_encoder` et `sam_mask_decoder`. Encodeur image et mémoire vidéo gelés.
Une seule passe synthétique avant/arrière, **zéro mise à jour d'optimiseur** :
gradients finis/non nuls sur les modules ciblés, aucun gradient encodeur image.
Pic mesuré 0,58 Gio CUDA, 1,60 Gio processus ; ce n'est pas un budget complet
d'apprentissage ni une mesure photographique. Les dépendances sont épinglées
dans `tests/segmentation-sam-cuda-requirements.txt` ; SAM provient du dépôt local
déjà disponible, extension optionnelle désactivée, sans nouveau poids téléchargé.

Le cache conserve les caractéristiques **brutes** de l'encodeur gelé. Les
projections haute résolution `conv_s0/conv_s1` appartiennent au décodeur et doivent
être calculées avec gradients après lecture du cache. Encadrer tout
`model.forward_image()` dans `no_grad` les gèlerait involontairement. Le cache
futur reste borné et distinct selon géométrie, source et empreinte de l'encodeur.

Les requêtes sont des coordonnées dans le repère officiel SAM 1024 ; les masques
incertains et toutes les transformations doivent rester cohérents. Les tokens
du masque unique et des trois propositions multiples, ainsi que leurs scores,
doivent être couverts. La meilleure proposition selon la vérité peut superviser
l'apprentissage ou servir au diagnostic, jamais à choisir le résultat primaire
d'inférence évalué. Celui-ci reste sélectionné par le score annoncé au préalable.

Avant une adaptation photographique : vérifier le contrat et l'alignement du
prétraitement sur deux cibles train, puis qualifier les nouvelles partitions.
Le catalogue fournit 41 candidats train et 12 candidats validation, mais les
quasi-doublons et événements multi-boîtiers restent à examiner. Les vingt photos
test restent verrouillées. Les références train déjà vues ne sont pas recyclées
en test. Les pseudo-cibles de distillation sont stockées séparément des références
humaines, avec provenance et sans promotion automatique vers `reviewed`.

Les mesures futures gardent la grille 512 historique et ajoutent la grille native
orientée et le F-score de contour existant, tolérance carrée de rayon deux pixels
(distance de Chebyshev, pas une tolérance euclidienne implicite). Réagrandir un
logit ne constitue pas un raffinement natif. Après choix et validation du modèle,
les exports ONNX et leurs contrats seront requalifiés avec le chantier moteur ;
la faisabilité Python ne prouve pas leur parité ni leurs performances.

La documentation officielle fournit un [code d'affinage SAM 2](https://github.com/facebookresearch/sam2/blob/main/training/README.md).
Son exemple MOSE vise de grosses configurations ; il n'est pas le protocole de
notre petit pilote à encodeur gelé. Celui-ci reste à qualifier avant d'annoncer
un temps d'apprentissage ou une qualité atteignable.


### Contrat photographique T1 vérifié — 20 novembre 2026

Le [contrôle sur deux cibles train](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-sam-photo-fit-summary-v001-20261120T094127Z.json) passe :
parité exacte avant mise à jour avec le prédicteur officiel (logits/scores en
mode unique et multiple, repères natifs), 128 mises à jour des têtes par ordre,
paramètres gelés inchangés et checkpoints de têtes relus exactement. La réparation
de sérialisation des scalaires NumPy n'affaiblit pas le lecteur sécurisé.
Ce contrat reste un banc Python sans export ONNX ni qualification de qualité ;
le protocole de T2 et la nouvelle validation humaine sont encore nécessaires.


### Priorité de l'événement réservé — 20 novembre 2026

Une confirmation utilisateur regroupe le voyage du 60D (5–15 octobre 2025),
qui contenait aussi deux cas test. La [politique événementielle](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/raw/b5-transfer-event-safe-worklist-v002-20261120T095244Z.json)
quarantaine donc les 17 autres cas pour le transfert, sans réécrire l'historique.
Les filtres de préparation excluent les événements réservés avant lecture des
pixels ; un simple groupe boîtier/date n'est pas suffisant. Le catalogue manuel
de nouvelle validation contient seulement douze candidates et refuse l'import
de pseudo-masques. La confirmation des événements et l'annotation humaine
conditionnent T2 ; la réussite technique de T1 ne lève pas ce garde-fou.

### T2 exploratoire autorisé — nuit du 20 novembre 2026

Les 25 masques des 12 photos événementiellement disjointes ont été corrigés et
relus par l'utilisateur, puis figés pour la validation. Le train courant reste
limité à 47 objets sur huit photos ; la campagne ne le présente pas comme un
corpus représentatif. Le test réservé et le voyage 60D mis en quarantaine
restent fermés. L'utilisateur autorise deux entraînements des têtes SAM puis
leur évaluation différée et la veille du PC ; les poids officiels locaux sont
réutilisés sans nouveau téléchargement.

La chaîne est `study_sam_transfer.py` (train seul),
`evaluate_sam_transfer.py` (validation après les deux graines),
`run_sam_campaign.py` (processus possédés, budgets, enregistrement puis veille).
`sam_transfer_data.py` porte les guides train et le cache borné des seules
caractéristiques brutes de l'encodeur figé. États et protocoles sont épinglés
avant lancement ; aucune sélection automatique en production. Le détail et les
limites restent dans le [rapport unique](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/analyses/analyse-detection.md).

## Plan d'action du détourage guidé — 21 novembre 2026

L'utilisateur entoure grossièrement un objet ou peint sa zone. IPR utilise la
forme du guide et les pixels proches pour proposer un masque précis. Le guide
peut déborder, laisser des trous ou s'arrêter avant une partie visible de
l'objet. Le masque doit pouvoir se resserrer **et** s'étendre là où la photo le
justifie, tout en conservant l'identité de l'objet désigné. L'utilisateur
compare le résultat à son tracé, l'applique ou l'annule, puis peut le retoucher.

### 1. Préparer les entrées et le banc

- Réutiliser l'annotateur local et ses outils de polygone et pinceau. Enregistrer
  séparément le geste approximatif et le masque de référence, dans le repère
  de la source orientée. Rasteriser le polygone fermé en surface et les traits
  de pinceau selon leur largeur. Traiter le bord et l'extérieur du guide comme
  des indications souples. Un fond explicitement marqué pourra servir de
  contrainte si ce geste est ajouté ensuite.
- Figer deux familles de guides reproductibles pour chaque référence
  admissible. Pour le tracé, simplifier et décaler localement le contour. Pour
  le pinceau, simuler des traits qui couvrent l'essentiel de l'objet, avec
  quelques débordements et oublis. Garder une peinture très partielle comme
  épreuve de récupération. Varier leur difficulté et conserver les paramètres
  et graines. Ajouter un petit échantillon de gestes à main levée, dessinés sur les
  photos seules avant de voir les propositions. Un guide synthétique dérivé
  du masque peut simplifier la tâche, donc présenter ses résultats à part.
- Préparer le premier comparatif sur les **25 références relues de 12 photos**
  et utiliser les **47 masques relus de huit photos** comme point de départ
  pour le train du pilote. Garder les groupes événementiels et captures
  disjoints, le test réservé fermé et les pixels incertains exclus de la perte
  et des mesures. Inventorier en plus, dans le stock existant, les scènes où
  manquent des exemples d'apprentissage. Priorités aux branches fines, bords
  d'ouvrages, trous de prises, ombres portées, parties occultées et objets
  adjacents. Pour la première extension, viser 20 à 30 masques sur 10 à 15
  captures de plusieurs séances, puis ajuster ce volume aux erreurs observées.

**Livrable D2.1.** Manifeste versionné avec sources, révisions, partition,
guides et difficultés, export visuel guide/référence et bilan des manques du
train. Le premier banc peut démarrer avec les photos disponibles.

### 2. Établir le témoin puis essayer le CNN

1. Mesurer d'abord le **guide brut**, puis un **affinage classique** qui recale
   la frontière sur les couleurs et gradients locaux. Le témoin doit être
   capable d'ajouter et de retirer des pixels. Un filtre qui lisse simplement
   le trait ne permet pas de vérifier cette capacité.
2. Construire un **petit CNN résiduel** recevant le RGB à l'échelle native, le
   guide rasterisé et, à évaluer, la distance signée à son bord. Le réseau
   prédit des corrections de masque dans une région de travail qui comprend
   une marge extérieure. Des tuiles natives se recouvrent pour apporter le
   voisinage et éviter les coutures. Garder le contexte de la zone entière si
   le pilote confond des objets voisins, par exemple avec un aperçu de la
   région en entrée complémentaire. Comparer des entrées identiques avec et
   sans indices d'image lors d'un contrôle pour vérifier que le CNN exploite
   réellement les pixels. Tester aussi les guides incomplets loin du bord
   initial, pour repérer les cas où la région de travail serait trop serrée.
3. Entraîner brièvement sur les paires guide/masque du train, avec une perte
   qui équilibre les pixels à ajouter, à retirer et à conserver près du
   contour. Inspecter les cas de fond inclus, trous refermés, détails effacés
   et changement d'objet. Comparer le CNN et le témoin sur les mêmes guides.
   SAM peut être essayé en variante si son entrée représente fidèlement le
   tracé ou la peinture. Un clic extrait du guide définit une autre tâche,
   utile comme repère historique.

**Livrable D2.2.** Un prototype local avec une planche par cas montrant la
photo, le guide, le témoin, le masque du CNN et la référence. Les prédictions
sont évaluées à la définition de la source, à partir de détails natifs. Un
masque produit à 512 px puis agrandi est un témoin de résolution, si utilisé.

### 3. Qualifier la qualité et le coût

Figer les méthodes, paramètres et critères avant le premier comparatif.
Comparer par photo, famille et type de guide. Mesurer l'IoU, le score de
contour à 2 et 5 pixels natifs, les pixels ajoutés à tort ou manquants, et le
nombre de cas dégradés par rapport au guide et au témoin. Vérifier à l'œil les
petites ouvertures, les branches, les cheveux, les ombres et les objets
adjacents. Mesurer aussi la durée à la première demande et après réutilisation
des calculs, la mémoire et le coût par taille de zone sur la machine hôte.

Pour retenir un candidat, chercher un gain de contour face au témoin
classique sur les deux types de guides, avec une amélioration visible sur
les cas fins et des régressions examinées par famille. Un changement d'objet,
un trou net bouché ou une branche bien visible effacée sont des échecs de
découpe, même lorsque l'IoU reste élevée. Examiner les résultats sur des
tracés réels avant d'étendre le corpus ou le budget d'apprentissage. Figer
les seuils quantifiés de livraison à partir du témoin et du premier pilote,
puis les vérifier sur un lot distinct du développement.

**Livrable D2.3.** Comparatif technique et visuel, JSON de mesures versionné et
décision argumentée sur la méthode à intégrer. Si le témoin suffit au
périmètre validé, il peut remplir le contrat d'affinage.

### 4. Raccorder les masques dans IPR

- Réutiliser le pinceau, l'aperçu de masque et le repère de création des
  [réglages locaux](../../src/core/LocalAdjustments.h). Ajouter le tracé fermé
  et une action « Affiner ». Vérifier le rendu proposé avant application,
  l'annulation, l'historique et la reprise de retouches manuelles.
- Produire un masque raster lié à la source, avec dimensions, coordonnées et
  version du format. Qualifier le stockage associé à la recette, premier
  candidat pour conserver les bords fins. Vérifier la sauvegarde/réouverture
  sans recalcul et le suivi du zoom, du recadrage et de la rotation. Traiter
  une source ou un actif manquant avec un message lisible.
- Si un CNN est retenu, qualifier sa parité PyTorch/ONNX Runtime, le calcul
  par tuiles, l'annulation asynchrone et les budgets mémoire sur CPU et GPU.
  Tester les commandes du panneau sur les familles de photos retenues et
  faire valider le geste complet dans IPR avant de passer à la détection.

### 5. Ajouter la détection après stabilisation

Conserver dès maintenant la catégorie, la description et les relations utiles
entre objets dans les annotations. Une fois le détourage guidé validé dans
IPR, préparer un banc dédié aux préfiltres ciel, arrière-plan, humain et animal,
puis évaluer comment une région détectée peut servir de guide au détourage.
Cette étape demande des annotations de présence, absence et exhaustivité
ainsi que ses propres mesures de précision et de rappel. Plus tard, entraîner
ou raccorder un modèle qui relie les mots et descriptions aux régions pour la
sélection par texte, prévue après la version stable.

## Planning du détourage guidé — 24 novembre 2026

Le banc D2 a un candidat classique à 12 pixels et un témoin conservateur
à 8 pixels. Sur le lot de développement, le premier améliore 14 gestes
sur 16 avec un gain apparié médian de 0,081 point d'IoU. La revue montre
un gain visible sur certains contours nets et des erreurs près des
occlusions au pinceau. Le geste seul reste la référence utilisateur.
Les mesures et exemples sont consignés dans le
[rapport de détection](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/analyses/analyse-detection.md).

Les créneaux sont indicatifs, en heure de Paris. Chaque étape dépend
du résultat de la précédente. Une attente de gestes ou une régression
repousse les étapes aval.

| Créneau | Étape | Qui | Livrable et décision |
| --- | --- | --- | --- |
| 24–25 novembre | D2.2, éprouver les jonctions et occlusions | Codex | Rejouer 8 et 12 px comme témoins. Tester une variante qui conserve le geste quand plusieurs bords locaux se concurrencent. Contrôler mains, cordes, trous, branches et contact ouvrage/eau. |
| 26 novembre | D2.3, préparer la confirmation indépendante | Codex | Figer une seule configuration par type de geste admis au test. Préparer huit photos hors développement, les références relues et la planche source seule. Garder la réserve fermée et figer les critères avant les nouveaux gestes. |
| 27–30 novembre, selon disponibilité | Collecter les gestes de confirmation | Utilisateur | Un contour et une peinture sur chacune des huit photos, soit 16 gestes naturels. Les masques précis existent ou sont préparés séparément. Prévoir environ 20 à 30 minutes hors éventuelle relecture d'une référence. |
| 30 novembre–1er décembre, après réception | D2.3, évaluer une seule fois les nouveaux gestes | Codex | Comparer les candidats figés au geste seul, chiffrer le coût sur la machine hôte et préparer une revue visuelle ciblée. Statuer séparément sur le contour et la peinture. |
| 1er–3 décembre, si D2.3 est concluant | D3, intégrer le calcul au moteur expérimental | Codex | Qualifier les résultats et coordonnées à résolution native, l'annulation, la latence et la mémoire. Le candidat classique peut être raccordé sans ONNX. Un CNN, s'il est retenu, utilise l'ONNX Runtime déjà présent. |
| Après D3 | D4, vérifier le geste dans IPR | Codex puis utilisateur | Action « Affiner » à la demande, aperçu, annulation, conservation du masque à la réouverture et suivi de la géométrie. Validation visuelle avant livraison. |

### Critères proposés pour la confirmation

**Décision du 28 novembre 2026.** L'état actuel est accepté pour la bêta.
Codex prépare le candidat SAM 2.1 Tiny adapté à 8 192 pas et ses mesures de
parité ONNX. Claude unifie le parcours du masque calculé avec le clic, la
peinture et le contour et assure la migration des sidecars format 14. La
qualification de la qualité sur gestes réels et les améliorations de contour
reprennent pour la stable. Le [rapport B5](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/analyses/analyse-detection.md)
consigne le choix du poids, la parité mesurée et l'état du lot indépendant.

- Reprendre le seuil de 0,25 point d'IoU du banc. Sur 16 gestes,
  viser au moins trois améliorations de cette ampleur et au plus deux
  régressions de cette ampleur. Exiger une médiane appariée positive ou
  nulle pour chaque type de geste retenu et un gain de bordure observable
  à 2 ou 5 pixels. Lire les résultats par type et par scène.
- Préserver exactement le masque en dehors de la bande. Une correction
  qui bascule sur une autre personne, ferme une ouverture nette ou
  efface un détail important bloque le cas, indépendamment de l'IoU.
- Si seul le contour franchit les critères, préparer l'action
  expérimentale pour ce geste. La peinture garde son comportement
  manuel. Si aucun geste ne franchit les critères, conserver le
  banc pour poursuivre en D2.
- Figer le budget de latence et de mémoire avant la campagne moteur,
  à partir des mesures de la machine hôte et des attentes dans l'IHM.

La participation utilisateur commence lorsque le lot de confirmation
est prêt. La détection automatique D5 vient après validation du geste
dans IPR. Le texte reste prévu après la version stable.

## Décision pour la v1 et clics dans « Affiner » — 20 décembre 2026

L'utilisateur retient **SAM 2.1 Tiny** pour la v1. Le réseau propre à IPR
rejoint les améliorations de la version stable
([feuille de route](roadmap-stable.md), section 9).

Mesures de Codex sur les 14 références manuelles, en correction nette
pondérée du geste (branche `patch_detection`, un geste réaliste par photo) :

| Méthode | Correction nette |
| --- | --- |
| SAM 2.1 sans clic, tel que livré dans la bêta | 22,97 % |
| SAM 2.1 avec les clics de l'utilisateur | **42,29 %** |
| Réseau propre, essai 4 | 18,55 % |
| Réseau propre, retrait ancré (seuil 1,0) | 20,41 % |

Les clics doublent presque la correction : IPR les transmet donc au modèle.
« Affiner » analyse la photo une fois, puis chaque clic ne demande que le
décodeur de masques. Contrat :

- `MaskRefinement::propose` rend la proposition et la session (modèle,
  analyse, invite du geste) ; `answer` la reprend avec les clics ; `covers` dit
  si l'analyse montre encore les clics.
- Un clic positif hors de la zone analysée l'élargit, avec une nouvelle
  analyse. Un clic négatif hors de la zone est sans effet.
- Les clics sont placés dans le repère du masque et ramenés à la photo. Ils
  guident la proposition et ne sont pas enregistrés : la recette garde la
  correction appliquée, au format courant.
- Sans le modèle, l'affinage classique ne reçoit pas de clic.

**Variantes écartées.** Codex a rejoué quatre façons de combiner les clics et les
points automatiques, avec une règle fixée d'avance : au moins 3 points de gain sur
les 14 références. La meilleure en gagne 2,38 (44,67 %) ; la règle actuelle reste
(branche `patch_detection`, commit `34c6d1c`).

**Limites.** Sur les 37 références réunies (les 14 manuelles et 23 relues, dont
les omissions sont petites), SAM avec clics est à −6,1 % : quand le geste est
déjà presque juste, il déborde. L'aperçu avant application reste donc
nécessaire, et la cible de 85 % n'est pas atteinte
([#41](https://github.com/KimntexX/IPR/issues/41)).
