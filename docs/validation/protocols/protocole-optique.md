# Protocole — Corrections optiques

Version 1 — 10 octobre 2026. Statut : recette prête, validation photographique
à effectuer. Appliquer le [socle commun](protocole-commun.md).

Choisir un RAW avec LCP compatible et identifiable : lignes droites en bord
de cadre, aplat clair pour vignettage, bord contrasté au centre et dans les
coins pour CA latérale. Le corpus peut servir au repérage ; une prise dédiée
est préférable si ces conditions n'y sont pas réunies. Déclarer focalisation,
focale, ouverture et identités RAW/LCP, sans attribuer au modèle une correction
de franges longitudinales non implémentée.

## Matrice des options

| État | Correction objectif | Suppression CA |
| --- | --- | --- |
| A | Désactivée | Désactivée |
| B | Activée | Désactivée |
| C | Désactivée | Activée |
| D | Activée | Activée |

Même RAW/DCP/WB/réglages ; modifier seulement ces options. Relever statut de
profil, export et crop natif à 100 %. Le groupe `optique` du générateur
produit A/B pour l'objectif et A/C pour la CA, mais pas D (deux options actives).
Compléter D dans l'IHM ou un test moteur dédié ; aucun argument CLI combiné
n'est proposé.

Mesurer courbure/déplacement des lignes, ratio centre/coins d'un aplat,
séparation des contours R/G/B, bords exposés/remplis et dimensions. Éclairage
non uniforme et optique mal identifiée limitent la conclusion. Corriger la
géométrie change les correspondances pixels : pas de MAE directe LR/IPR
sans recalage. CA seule et objectif seul doivent être indépendants ; absence
de LCP/paramètre compatible doit donner un état explicite, pas un faux succès.

Tester cache, changements rapides, retour A, redémarrage/sidecar, ressource
absente et cohérence aperçu/export. `cameraProfileEngineTests` et
`editorRawDevelopmentTests` couvrent des cas synthétiques, pas la qualité
photographique de tous les objectifs. Rapport unique Optique à créer lors de
la campagne ; renvoyer depuis Base RAW sans dupliquer ses mesures.

## Série à préparer pour l'issue #26 — 30 novembre 2026

**Deux sujets, un trépied.** Pour le vignettage, photographiez un ciel
couvert uniforme ou un mur clair mat, éclairé régulièrement jusque dans les
coins. Évitez soleil, reflets et ombre portée. Mettez légèrement au point
ailleurs pour effacer la texture. Pour la distorsion, choisissez une façade ou
un quadrillage dont des lignes droites longent les quatre bords. Placez le
boîtier face au plan, sans inclinaison, et faites la mise au point sur lui.

| Boîtier | Réglages | Prises minimales |
| --- | --- | --- |
| R6 Mark III | RF 24–105 mm F2.8 L IS USM Z, RAW plein cadre, 24, 50 et 105 mm | Une image par sujet et par focale, soit 6 RAW |
| R6 Mark III | Même objectif, mode de recadrage **APS-C 1,6×** activé sur le boîtier, à 24 mm | Une image de la façade, soit 1 CR3 |
| EOS 60D | RAW CR2, avec un seul objectif EF ou EF-S reconnu par Lightroom et IPR. Prendre trois focales accessibles, basse, médiane et haute | Une image par sujet et par focale, soit 6 RAW |

Utilisez le mode manuel, ISO 100, f/5,6 si disponible aux trois focales.
Sinon, gardez la même ouverture possible sur tout le zoom. Réglez la vitesse
pour exposer l'aplat au milieu de la plage sans zone écrêtée. Laissez des
détails visibles le long des bords de la façade. Un recadrage fait uniquement
dans Lightroom ne produit pas le CR3 1,6× attendu.

**Deux exports Lightroom par RAW.** Réinitialisez le développement,
choisissez **Camera Neutral** et la balance **Telle quelle**. Mettez netteté,
réduction du bruit et réglages créatifs à zéro. Gardez recadrage et
transformation neutres. Décochez **Supprimer l’aberration chromatique**
pour les deux exports. Pour le premier, désactivez la correction du profil.
Pour le second, activez-la avec Distorsion et Vignettage à 100 si ces
curseurs sont disponibles. Si Lightroom affiche « Paramètres de l’appareil
photo » ou un profil intégré, gardez ce choix et notez-le.

Exportez en **TIFF RGB 16 bits, sRGB, taille native**, sans netteté de sortie.
Déposez les deux versions dans `tests/image/base/objectif/`, par exemple
`6V1A9999-LR-Optique-Off.tif` et `6V1A9999-LR-Optique-On.tif`.
Conservez les RAW correspondants à la racine de `tests/image/base/`.
Indiquez les noms des RAW du mur, de la façade et du recadrage 1,6×.
Le banc vérifie les métadonnées avant de comparer les structures recalées
et les gains de vignettage du centre aux coins.
[Issue #26](https://github.com/KimntexX/IPR/issues/26)

## Mesurer un objectif avec l'assistant — 5 décembre 2026

L'assistant d'objectif (branche `patch_lens_assistant`, pas encore dans `dev`) crée le profil d'un objectif sur un
boîtier. Il mesure la distorsion et les franges colorées sur des photos d'une scène lointaine, et le vignettage sur des
aplats. Ce profil ne vaut que pour ce boîtier et cet objectif. Il sert jusqu'à 10 % au-delà des focales mesurées : il
faut donc mesurer les deux bouts d'un zoom. Le mode d'emploi rejoindra le chapitre « Optique » du manuel avec
l'assistant.

**Réglages communs.** RAW, mode manuel, 100 à 400 ISO, mise au point manuelle à l'infini. Coupez la stabilisation
sur l'objectif **et** sur le boîtier.

**La scène.** À chaque focale, 9 photos à f/8, sur trépied si possible :
- visez des bâtiments détaillés à plus de 100 m, sans premier plan proche, avec peu de ciel, sans arbres agités ni
  passants ;
- faites 3 rangées de 3 photos, de gauche à droite, en décalant d'une demi-image à chaque fois ;
- gardez la même exposition et la même mise au point pour les 9.

**Les aplats.** Aux mêmes focales, une photo par ouverture. Plaquez un diffuseur blanc contre l'objectif (plastique
opalin ou feuille blanche bien tendue), puis visez un ciel uniforme ou un mur clair. Placez l'histogramme vers le
milieu, sans zone brûlée. Sans aplat, le vignettage n'est pas mesuré.

**Plan pour le Sigma 70-200 mm F2.8 DG OS HSM S018 sur le R6 Mark III.**

| Série | Focales | Réglages | Photos |
| --- | --- | --- | --- |
| Scène | 70, 100, 135 et 200 mm | f/8, 9 photos par focale | 36 |
| Aplats | 70, 100, 135 et 200 mm | f/2,8, f/4, f/5,6 et f/8 | 16 |

Rangez les photos dans `tests/image/objectifs/sigma-70-200/scene` et `tests/image/objectifs/sigma-70-200/aplats`,
sans les trier par focale : IPR la lit dans les fichiers. L'assistant trie aussi lui-même les scènes et les aplats, et
dit quelles photos refaire.

Le profil obtenu est ensuite comparé à ceux d'Adobe et de Lensfun ([#26](https://github.com/KimntexX/IPR/issues/26)).
Le RF 24-105 mm F2.8 vient après le Sigma : selon le résultat, sa liste de prises pourra être raccourcie. Un objectif
derrière un multiplicateur se mesure comme un objectif à part ([#78](https://github.com/KimntexX/IPR/issues/78)).
