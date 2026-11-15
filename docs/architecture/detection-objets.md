# B5 — préparation de la détection de formes et d'objets

État au 15 novembre 2026 : **D1 intégré ; premier banc D2 exécuté**, sans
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
