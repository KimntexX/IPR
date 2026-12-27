*[Français](validation-summary.md) | [English](validation-summary_en.md)*

# Résumé de validation de la release

État au 20 décembre 2026 (dernier tag : `v0.9.211-beta`), préparé pour la
promotion de la v1 vers `main` ; la dernière release publiée est `v0.9.154-beta`. Ce résumé
reprend la [matrice de validation](https://github.com/KimntexX/IPR/blob/a81603c884d90e019b009aaf07005818489122f6/docs/validation/matrice-validation.md) ; les
mesures, analyses et preuves complètes restent sur la branche `dev`, au commit
dont cette version est issue (voir `release-manifest.json` à la racine) ; les
liens ci-dessous y mènent.

## Vérifications et distributions de cette release

- Source : le commit de `dev` inscrit dans `release-manifest.json`, avec sa CI
  complète verte. Chaque version validée est aussi étiquetée sur `dev`
  ([v0.9.211-beta](https://github.com/KimntexX/IPR/releases/tag/v0.9.211-beta)).
- Promotion filtrée : manifeste et empreintes vérifiés ; tests, analyseurs et
  mesures restent sur `dev`.
- Distributions autorisées : Windows x64 standalone (ZIP et installateur),
  avec ONNX Runtime 1.23.0 (DirectML) et les modèles de débruitage et de
  détection ; Windows x64 système, Linux en Flatpak (runtime KDE de Flathub),
  en AppImage (glibc 2.39 ou plus) et en archive Ubuntu standalone, **sans les
  fonctions d'IA** ; leur démarrage est vérifié en CI, pas encore sur un vrai
  bureau ([#88](https://github.com/KimntexX/IPR/issues/88)). Archive macOS autonome arm64 (Apple Silicon),
  construite et démarrée en CI depuis le 10 décembre 2026, mais **ni
  essayée sur un Mac ni signée par Apple** : proposée comme expérimentale,
  sans les fonctions d'IA ([#20](https://github.com/KimntexX/IPR/issues/20)). macOS
  Intel n'est plus construit depuis le 14 décembre 2026.
- Les modèles sont récupérés au moment de l'empaquetage depuis la préversion,
  et leurs empreintes SHA-256 sont contrôlées contre les manifestes
  `packaging/neural-model.json` et `packaging/segmentation-model.json`.
- Licences : chaque paquet porte les notices de ce qu'il livre, dont celles de
  Qt tirées de ses documents SPDX ; inventaire audité le 7 décembre 2026 dans
  [licenses/README.md](../../licenses/README.md).

Ces contrôles ne constituent ni une qualification de tous les Linux, ni un
test manuel complet sur des machines utilisateur sans outils de développement.

## Comment IPR est validé

- **Parité avec Lightroom** : pour chaque réglage, IPR et Lightroom rendent les
  mêmes photos de référence aux mêmes valeurs ; l'écart est mesuré, puis
  l'utilisateur compare visuellement. Lightroom sert de repère, pas de cible :
  certains écarts sont des choix techniques assumés.
- **Validation visuelle de l'utilisateur** pour chaque réglage et chaque
  panneau, avant sa livraison.
- **Tests automatiques** sur Windows, Ubuntu et macOS arm64 à chaque
  intégration ; les fonctions d'IA sont aussi vérifiées contre PyTorch sur des
  cas de référence.
- Une fonction validée seulement en partie a une issue qui dit ce qui reste.

## Boîtiers couverts

Canon EOS R6 Mark III (CR3) et Canon EOS 60D (CR2), développés par IPR
lui-même (LibRaw reste en secours). L'EOS R7 se développe aussi par IPR,
mais n'est plus suivi : son corpus est figé aux hautes sensibilités et il
sort du périmètre de la stable. Les autres boîtiers s'ouvrent par LibRaw,
sans validation dédiée. La loi de bruit du débruitage IA est mesurée pour le
R6 Mark III ; pour les autres boîtiers, elle est estimée sur la photo.

## Réglages validés

| Groupe | Réglages | Réserves |
|---|---|---|
| Lumière | Exposition, contraste, ombres, hautes lumières, noirs, blancs | Exposition non mesurée au-delà de ±2 EV ([#11](https://github.com/KimntexX/IPR/issues/11)) ; pivot du contraste propre à chaque image chez Lightroom ([#12](https://github.com/KimntexX/IPR/issues/12)) |
| Balance des blancs | Température, nuance | Bleus extrêmes vers 2000 K ([#10](https://github.com/KimntexX/IPR/issues/10)) |
| Couleur | Vibrance, saturation, mélangeur TSL, étalonnage des couleurs, couleur du point, courbes | Grands ciels bleus saturés à +100 (vibrance) |
| Effets | Texture, clarté, correction du voile, grain, flou | Halos de clarté en contre-jour ; voile sur les scènes nocturnes |
| Détail | Réduction du bruit, netteté calibrée sur Lightroom | IPR retire moins de bruit de luminance que Lightroom et garde plus de détail (choix technique) ; images très bruitées à améliorer ([#14](https://github.com/KimntexX/IPR/issues/14)) ; réglage Détail de la netteté ([#13](https://github.com/KimntexX/IPR/issues/13)) |
| Optique | Correction d'objectif, aberration chromatique latérale ; profils d'objectif d'Adobe s'ils sont installés, sinon de Lensfun | Intensité non réglable ; profils d'objectif à valider plus largement ([#26](https://github.com/KimntexX/IPR/issues/26)) ; profil enregistré par le boîtier dans le CR3 ([#45](https://github.com/KimntexX/IPR/issues/45)) |
| Base | Styles d'IPR Neutral, Standard et Vivid du 60D et du R6 Mark III ; Camera Neutral d'Adobe à l'ouverture s'il est installé ; noir automatique des profils DCP | Fidélité à Lightroom non mesurée ; noirs de nuit ([#38](https://github.com/KimntexX/IPR/issues/38)) ; profils mesurés sur mire après la v1 ([#39](https://github.com/KimntexX/IPR/issues/39)) |

## Panneaux de la bêta

Chaque panneau est livré et validé par l'utilisateur à l'usage ; sa validation
reste partielle, suivie par son issue.

| Panneau | Ce qui est validé | Suivi |
|---|---|---|
| Géométrie | Rotation, perspective, recadrage, redressement d'après les lignes | [#22](https://github.com/KimntexX/IPR/issues/22), [#30](https://github.com/KimntexX/IPR/issues/30) |
| Masques | Dégradés, pinceau, plage, contours, détourage guidé « Affiner », objet au clic ; corrections au clic dans « Affiner » vérifiées par les tests, pas encore par l'utilisateur | [#24](https://github.com/KimntexX/IPR/issues/24), [#41](https://github.com/KimntexX/IPR/issues/41), [#43](https://github.com/KimntexX/IPR/issues/43) |
| Retouche | Effacer, Corriger, Tampon, au pinceau ou à partir d'un objet ; suivi de la géométrie | [#28](https://github.com/KimntexX/IPR/issues/28), [#43](https://github.com/KimntexX/IPR/issues/43) |
| Débruitage IA | Réseau sur la mosaïque RAW, facultatif, désactivé par défaut | [#32](https://github.com/KimntexX/IPR/issues/32) |
| Assembler | Empilement antibruit, panorama horizontal ou vertical, fusion HDR | [#23](https://github.com/KimntexX/IPR/issues/23), [#25](https://github.com/KimntexX/IPR/issues/25), [#27](https://github.com/KimntexX/IPR/issues/27), [#42](https://github.com/KimntexX/IPR/issues/42) |

La qualification du bruit d'un boîtier se fait dans l'application (menu
Préférences) : elle mesure la loi de bruit sur une série de prises et
l'enregistre comme profil local ([#34](https://github.com/KimntexX/IPR/issues/34)).

Les fonctions d'IA (débruitage et détection d'objets) s'activent dans les
préférences et tournent sur la machine : aucune photo n'est envoyée.

## Flux de travail validés

Application de réglages et export par lot, sélection dans le menu du clic
droit, actualisation du dossier ouvert, filtre du ruban par étoiles,
étiquettes de couleur et marque, réglages enregistrés dans les fichiers
`.ipr` au format 17 (les anciennes versions restent lues), objets des masques
et retouches rangés dans le dossier `.ipr-data` de la photo, historique des
retouches, zoom en pleine résolution et comparaison Avant/Après, export JPEG,
PNG, TIFF et DNG. Le DNG (y compris flottant) est lu par Lightroom ;
Photoshop et DxO ne sont pas vérifiés ([#9](https://github.com/KimntexX/IPR/issues/9)).
Maintenir le clic sur le nom d'un réglage montre la photo sans lui. Une
signature en texte ou en image s'ajoute à une photo, à une sélection ou à
chaque export. Le menu
**Édition → Drives** envoie la photo ou la sélection en JPEG vers un serveur
drive-photo ([#81](https://github.com/KimntexX/IPR/issues/81)).

## Limites connues

- L'interface est en français et en anglais, selon la langue du système ou le
  choix des préférences ; le contrôle complet de l'anglais reste à faire
  ([#37](https://github.com/KimntexX/IPR/issues/37)).
- Les paquets Windows ne sont pas encore signés : Windows peut avertir au
  premier lancement ([#33](https://github.com/KimntexX/IPR/issues/33)).
- La détection d'objets utilise SAM 2.1. Sur 14 références, les clics
  dans « Affiner » corrigent 42 % de l'erreur du geste, contre 23 % sans clic.
  Sur un ensemble élargi à 37 références, où beaucoup de gestes sont déjà presque
  justes, l'erreur augmente de 6 %. Contrôler la proposition avant de l'appliquer ([#41](https://github.com/KimntexX/IPR/issues/41)).
- Le choix d'un objet travaille sur une vue de 2 048 pixels au plus : contrôler
  le masque à 100 % avant de valider une retouche.
- Le premier rendu d'un DNG HDR peut écrêter des hautes lumières : baisser
  l'exposition ([#40](https://github.com/KimntexX/IPR/issues/40)).
- drive-photo est le seul drive pris en charge, en envoi seulement ;
  **Ouvrir depuis un drive…** n'est pas disponible. Une photo d'un dossier
  synchronisé restée en ligne affiche une vignette d'attente ; l'ouvrir la
  télécharge ([#80](https://github.com/KimntexX/IPR/issues/80)).
- La validation porte sur les boîtiers ci-dessus, pas sur tous ceux du marché.
