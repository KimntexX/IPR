# B5 — préparation de la détection de formes et d'objets

État au 19 novembre 2026 : **D1 intégré ; prototype convolutif v002 global implémenté, contrôle synthétique réussi, qualité photographique non validée**, sans
qualification naturelle ni intégration neuronale B5 dans IPR. Précise le
[lot B5 de la feuille de route](roadmap-beta.md#8-b5--réseaux-de-détection-des-formes-et-des-objets).
Branche proposée : `patch_detection`, moteur d'abord, panneau sur une branche enfant.

## 1. Ce que B5 doit apporter à l'utilisateur

Trois gestes, par ordre de valeur :

| Geste | Sert à | Dépend d'un réseau ? |
| --- | --- | --- |
| **Cliquer sur un objet pour obtenir son masque** | Masques (B2), Retouche (B3), suppression assistée (B6) | Oui |
| **Redresser d'après les lignes de l'image** | Géométrie (B1) : proposition de rotation et de perspective | Non, à essayer d'abord sans |
| **Sélectionner le ciel ou le sujet** | Masques, comme les sélections automatiques de Lightroom | Oui, ou déduit du premier |

La détection d'objets avec classes (« voiture », « personne ») n'a pas de geste qui l'exige à ce
stade : **je propose de la reporter**. Le clic répond déjà au besoin sans nommer ce qui est cliqué, et
cela évite de promettre la reconnaissance de « tous les objets ».

Règle commune : une détection ne modifie jamais le rendu. Elle propose, l'utilisateur confirme et
corrige, et le résultat est un masque ordinaire, éditable et enregistré dans la recette.

## 2. Découpage proposé

| Palier | Contenu | Critère de passage |
| --- | --- | --- |
| D0 | Corpus, annotations, plans gelés, licences lues à la source | Manifeste figé, droits écrits. **Licences de code lues, poids en partie** |
| D1 | Lignes par méthode classique, sans réseau | Moteur et panneau intégrés ; [résultats et limites](../validation/analyses/analyse-detection.md) |
| D2 | Banc Python : segmentation au clic, modèles existants, hors IPR | Premier essai SAM 2.1 tiny et témoins exécuté à 8 threads ; synthèse contrôlée et six photos exploratoires ; annotations naturelles/réserve encore nécessaires |
| D3 | Moteur C++ : exécution, cache de l'analyse, coordonnées | Parité auteur/ONNX, coordonnées exactes après géométrie, annulation, mémoire bornée |
| D4 | Masque issu d'un modèle dans la recette et l'interface | Enregistrement et réouverture sans modèle, correction manuelle au pinceau |
| D5 | Ciel et sujet, si D2 montre qu'un clic ne suffit pas | Mesure dédiée |

D1 est utile même si le reste échoue, et précède tout réseau, comme le demande la feuille de route :
ne pas imposer un réseau si la méthode simple suffit. Il ne doit pas s'appuyer sur OpenCV, dont la
[sortie est planifiée](roadmap-couche-image-sans-opencv.md) : gradients, regroupement de segments et
points de fuite s'écrivent avec les noyaux déjà nécessaires.

## 3. Modèles à essayer, sans entraînement au départ

| Candidat | Rôle | Taille annoncée | Licence annoncée |
| --- | --- | --- | --- |
| MobileSAM | Segmentation au clic, léger | environ 40 Mo | Code Apache-2.0, poids non établis |
| SAM 2.1 tiny | Même usage, plus lourd | Fichier officiel reçu : 148,78 Mio | Code et poids déclarés Apache-2.0 ; téléchargement autorisé le 15 novembre |
| EfficientSAM | Autre compromis | à relever | Code Apache-2.0, poids non établis |

Tailles relevées dans un [tableau comparatif d'Ultralytics](https://docs.ultralytics.com/models/mobile-sam), de
seconde main. Un [paquet ONNX communautaire](https://huggingface.co/Heliosoph/sam-onnx) annonce un fonctionnement
quasi temps réel sur CPU : **à mesurer chez nous**. Licences [lues à la source](../validation/analyses/analyse-detection.md#d0--licences-lues-à-la-source)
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

**Les coordonnées.** La cible D3 analyse la source neutre réduite. Le masque doit
suivre la **photo**, avec les transformations inverses utilisées pour les clics.
Les formes manuelles et les retouches disposent désormais de leur repère de
création ; les corrections de suivi de novembre ne sont plus un travail absent.
Le champ de pixels neuronal doit respecter ce contrat, y compris après recadrage.
Le banc D2 commence sur des JPEG orientés/convertis sRGB, ce qui ne qualifie pas
encore une entrée neutre du pipeline IPR.

**Le cache.** Le résultat de l'encodeur dépend de la source, pas des réglages. Une clé par empreinte de
source, un plafond, et une perte sans conséquence : il se recalcule.

## 6. Validation

Le [protocole courant](../validation/protocols/protocole-detection.md) fixe le
banc local, les témoins, les annotations incertaines et les limites des premiers
essais. Le [rapport](../validation/analyses/analyse-detection.md) conserve les
campagnes chronologiques ; les JSON restent canoniques. Le modèle préentraîné
est un étalon pour préparer l'apprentissage IPR, sans décision de remplacement
du futur modèle ni entraînement lancé à ce stade.

Gardée séparée de la qualité de reconstruction de B3, comme le demande la feuille de route.

- **Corpus :** les photos de l'utilisateur, séparées par séance et par boîtier, jamais des recadrages d'une
  même rafale. Prévoir environ cent objets avec l'[annotateur manuel de banc](../validation/tools/annotateur-segmentation.md) pour le comparatif D2, répartis en classes de
  difficulté : objet net sur fond simple, feuillage et cheveux, objet fin, occlusion, faible lumière, bruit.
- **Mesures :** IoU et qualité de bord par classe, nombre de clics pour atteindre un seuil, erreur d'angle pour
  les lignes, temps de l'analyse et du clic, mémoire.
- **Témoin :** une sélection par plage de couleur et de luminance. Si le modèle ne le bat pas, il ne se justifie pas.
- **Abstention :** définir avant les données finales quand le système refuse de proposer.

## 7. Ce qu'il me faut de l'utilisateur

1. **Accord sur le périmètre** : clic et lignes d'abord, détection avec classes reportée. **Donné le 5 novembre 2026.**
2. **Annotation :** outil local prêt le 15 novembre ; commencer par cinq objets
   de développement pour sa prise en main, puis constituer environ cent objets.
   Cette quantité vise le comparatif D2, pas la suffisance d'un entraînement depuis zéro.
3. **Pour finir D1 :** des photos de bâtiments, façades et intérieurs, prises en contre-plongée, et un avis sur les
   propositions une fois raccordées à l'interface.

## 8. Corpus du futur modèle — décision du 16 novembre 2026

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

Le [guide détaillé du corpus](../validation/tools/constituer-corpus-segmentation.md)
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

Le [prévol actuel](../validation/raw/b5-learning-readiness-v001-20261118T132000Z.json)
refuse l’apprentissage : 32 objets sur une seule prise train, validation vide.
Le [diagnostic](../validation/raw/b5-reviewed-diagnostic-v001-20261118T132448Z.json)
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

La [preuve technique](../validation/raw/b5-conv-model-preparation-v002-20261118T221616Z.json)
porte sur une entrée synthétique 512×512 en F32/CPU, avec quatre threads.
Elle vérifie l’égalité du chemin direct et du chemin à encodage conservé.
Les durées sont celles d’un seul passage, pas un budget d’inférence qualifié.
Le raffinement local en haute définition n’est pas encore implémenté ; cette
architecture seule ne prouve donc pas un gain sur les petites prises. La forme
du modèle, ses pertes et sa capacité seront jugées sur le pilote indépendant.

Le [lot d’annotation](../validation/raw/b5-conv-annotation-plan-v002-20261118T221501Z.json)
prépare 27 références supplémentaires sur 12 photos, sans téléchargement de poids.
Le calendrier d’apprentissage, le chargeur final et l’export ONNX ne sont pas
annoncés terminés : ils suivent la réception et l’audit de ces références.
SAM reste le témoin figé. Aucun raccordement de production n’est effectué.


## Réception du lot et état opérationnel — 19 novembre 2026

Le [lot figé](../validation/raw/b5-conv-pilot-input-v001-20261119T125017Z.json) contient 47 masques train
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
[contrôle de 32 pas](../validation/raw/b5-conv-smoke-result-v001-20261119T125220Z.json) s’achève sans erreur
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

Le [contrôle GPU](../validation/raw/b5-conv-cuda-qualification-v001-20261119T131134Z.json) teste la RTX 3060 12 Gio,
FP32 avec TF32 désactivé. Sortie maximale CPU/GPU : écart 7,45×10⁻⁸, critère
accepté. Les gradients sont finis mais le critère élémentaire initial échoue :
un biais du dernier décodeur présente environ 4,4×10⁻⁵ d’écart, norme relative
L2 0,00103. Le seuil n’est pas relâché a posteriori. Le
[diagnostic indépendant](../validation/raw/b5-conv-cuda-gradient-diagnostic-v001-20261119T131339Z.json) en F64 sur
64×96 donne 1,11×10⁻¹⁶ en sortie et 5,55×10⁻¹⁷ sur les gradients. Cela est compatible
avec des différences numériques FP32 ; l’identité des trajectoires CPU et CUDA
n’est pas qualifiée. Le programme doit conserver cette limite dans les futurs
comparatifs, sans annoncer une égalité bit à bit entre matériels.

Un [essai CUDA complet d’un pas](../validation/raw/b5-conv-cuda-runner-result-v001-20261119T131431Z.json) passe avec
les données réelles, le même code, gradients déterministes acceptés par PyTorch,
et sauvegarde finale. Le support est fonctionnel pour de futurs essais contrôlés ;
il ne valide ni la qualité du modèle ni une concordance stricte des mises à jour
CPU/GPU. Le coût d’un apprentissage GPU complet n’est pas extrapolé du seul temps
de passage avant de disposer d’une mesure adaptée.


## Verdict du premier pilote convolutif — 19 novembre 2026

Le [pilote 2×1 024 pas](../validation/raw/b5-conv-cpu-pilot-summary-v001-20261119T130701Z.json) est terminé :
aucun checkpoint n’est retenu pour IPR. IoU moyenne par photo sur la validation :
0,364 et 0,092 pour les deux graines, 0,344 pour le témoin combiné, 0,915 pour SAM.
Ce sont cinq photos/quatre groupes, métriques sur grille 512, pas des résultats
généralistes ni une qualification des contours natifs.

Le [diagnostic](../validation/raw/b5-conv-cpu-pilot-diagnostic-v001-20261119T134647Z.json) identifie une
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
en RAM. Le contrôle ponctuel de [concordance](../validation/raw/b5-global-prompt-input-concordance-v001-20261119T174033Z.json)
vérifie bit à bit RGB, masque et guides sur les 59 références par rapport à la
préparation Git historique ; aucun ancien moteur n’est maintenu ou sélectionnable.
Stockage RGB/masques préparés : environ 59 Mio, hors petit cache RGB source.

Le [contrôle synthétique figé](../validation/raw/b5-global-prompt-gate-plan-v002-20261119T173119Z.json) et son
[résultat](../validation/raw/b5-global-prompt-gate-result-v002-20261119T173119Z.json) passent sur les deux graines,
1 024 pas chacune, GPU FP32, sans images naturelles : IoU moyennes 0,992 / 0,981,
rappel des parties éloignées 0,996 / 0,991, tous les clics respectés. Les 80 exemples
représentent 48 scènes, dont 32 paires de cibles sur une même image. Ce contrôle
qualifie une capacité de guidage et ne qualifie ni les objets photographiques,
ni une reconnaissance de classe, ni les contours natifs.

Le [pilote photographique v002](../validation/raw/b5-global-prompt-photo-summary-v001-20261119T175041Z.json) reste
insuffisant : moyennes par photo de validation **0,116 / 0,158**, contre 0,344
pour le combiné et 0,915 pour SAM. Aucun checkpoint n’est retenu pour IPR.
Les changements sont un ensemble (contexte, conditionnement, coordonnées, perte,
sampler, taux d’apprentissage et matériel) : les scores ne mesurent pas l’effet
isolé d’un seul ajout. Le prochain diagnostic doit vérifier l’ajustement sur
un petit lot train avant une nouvelle recherche de variantes sur la validation.


## Préparation du transfert et de la distillation — 20 novembre 2026

La campagne nocturne confirme un fort écart train/validation. La suite préparée
compare d'abord SAM 2.1 tiny intact à une adaptation des têtes, puis envisage la
distillation vers le CNN courant. Le [plan figé](../validation/raw/b5-transfer-preparation-plan-v001-20261120T092313Z.json)
ne remplace ni le modèle de production ni les annotations. Aucune traduction ni
modification du worktree moteur de Claude n'est réalisée ici.

La [faisabilité GPU](../validation/raw/b5-sam-transfer-feasibility-v001-20261120T091646Z.json) charge les poids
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

Le [contrôle sur deux cibles train](../validation/raw/b5-sam-photo-fit-summary-v001-20261120T094127Z.json) passe :
parité exacte avant mise à jour avec le prédicteur officiel (logits/scores en
mode unique et multiple, repères natifs), 128 mises à jour des têtes par ordre,
paramètres gelés inchangés et checkpoints de têtes relus exactement. La réparation
de sérialisation des scalaires NumPy n'affaiblit pas le lecteur sécurisé.
Ce contrat reste un banc Python sans export ONNX ni qualification de qualité ;
le protocole de T2 et la nouvelle validation humaine sont encore nécessaires.


### Priorité de l'événement réservé — 20 novembre 2026

Une confirmation utilisateur regroupe le voyage du 60D (5–15 octobre 2025),
qui contenait aussi deux cas test. La [politique événementielle](../validation/raw/b5-transfer-event-safe-worklist-v002-20261120T095244Z.json)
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
limites restent dans le [rapport unique](../validation/analyses/analyse-detection.md).
