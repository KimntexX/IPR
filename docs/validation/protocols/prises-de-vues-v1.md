# Photos à prendre pour la v1

État au 5 décembre 2026. Cette page rassemble toutes les prises encore attendues pour la première stable (EOS 60D
et EOS R6 Mark III), par ordre de priorité. Le détail de chaque série est dans le protocole indiqué.

## Ce qui bloque la v1

| Ordre | Sujet | Boîtier | Photos | Protocole | Dossier sous `tests/image/` |
| --- | --- | --- | --- | --- | --- |
| 1 | **Mesure du Sigma 70-200** avec l'assistant d'objectif : 36 scènes et 16 aplats | R6 Mark III | 52 | [Optique, « Mesurer un objectif avec l'assistant »](protocole-optique.md) | `objectifs/sigma-70-200/scene` et `aplats` |
| 2 | **Panorama** : un horizontal et deux verticaux (séries 1 à 3) | R6 Mark III | 11 à 17 | [Panorama](protocole-panorama.md) | `panorama/r6iii-1-…` à `r6iii-3-…` |
| 3 | **Empilement** : une rafale au trépied et une à main levée (séries 1 et 2) | 60D | 32, et 2 feuilles de nom | [Empilement](protocole-empilement.md) | `empilement/60d-1-fixe`, `60d-2-main-levee` |
| 4 | **Bruit, séance de contrôle** avec l'assistant de qualification, à 1600 ISO | R6 Mark III et 60D | 24 par boîtier | Manuel, chapitre « Bruit », section « Qualifier le bruit d'un boîtier » | `bruit-controle/r6iii-iso1600`, `60d-iso1600` |

**La mesure du Sigma** sert aussi à P1 : aucun des profils d'Adobe testés ne corrige l'aberration chromatique
latérale, et l'assistant la mesure. Le profil obtenu donne donc enfin un cas où elle est réellement corrigée.

**La séance de contrôle du bruit** ne remplace pas les qualifications d'octobre (R6 Mark III) et du 13 novembre
(60D, 136 RAW), qui restent au catalogue. Elle vérifie que l'assistant de l'application retrouve, sur une séance
indépendante, la loi déjà mesurée. Il faut, à 1600 ISO, 8 noirs au 1/200 s bouchon fermé, et 8 niveaux d'aplat pris
deux fois chacun, sur trépied et sous un éclairage continu ([#34](https://github.com/KimntexX/IPR/issues/34)).

## Confort, à faire quand l'occasion se présente

| Sujet | Boîtier | Photos | Protocole |
| --- | --- | --- | --- |
| **HDR** : deux séries au trépied, au retardateur (extérieur, intérieur avec fenêtre), par temps clair | R6 Mark III, puis 60D | 20 par boîtier | [Fusion HDR](protocole-hdr.md), séries 1 et 2 |
| HDR à main levée et sujet mobile | R6 Mark III et 60D | 11 à 15 par boîtier | [Fusion HDR](protocole-hdr.md), séries 4 à 6 |
| Panorama : vertical au 60D, premier plan proche, sol et végétation aux bords | 60D, R6 Mark III | 13 à 17 | [Panorama](protocole-panorama.md), séries 4 à 6 |
| Empilement : sujet mobile, Lune au 60D | R6 Mark III, 60D | 66 et plus | [Empilement](protocole-empilement.md), séries 3 et 4 |
| Comparaison des profils d'objectif à Lightroom (mur, façade, recadrage APS-C), avec deux exports TIFF par RAW | R6 Mark III (RF 24-105), 60D | 13 RAW | [Optique, « Série à préparer pour l'issue #26 »](protocole-optique.md) |
| Mesure du RF 24-105 avec l'assistant, après le Sigma : sa liste pourra être raccourcie | R6 Mark III | à définir | [Optique](protocole-optique.md) |

## Après la v1

| Sujet | Boîtier | Protocole |
| --- | --- | --- |
| Ciel étoilé, pour le gain de définition ([#76](https://github.com/KimntexX/IPR/issues/76)), par nuit claire et sans lune | R6 Mark III | [Empilement](protocole-empilement.md), série 5 |
| Un objectif derrière un multiplicateur, quand l'utilisateur en aura un ([#78](https://github.com/KimntexX/IPR/issues/78)) | — | Une photo suffit pour lire ce que le boîtier écrit |

## Déjà fait : ne pas refaire

- Qualification du bruit : R6 Mark III (octobre) et 60D (136 RAW, 13 novembre).
- Panorama du 60D à main levée, en horizontal et sur deux rangées.
- Empilement sur rafales du R6 Mark III (dont `6V1A9539`) et sur la Lune au R6 Mark III.
- Séries HDR du 60D du 13 novembre : faussées par le scintillement d'une lampe, elles ne sont pas à refaire telles
  quelles. Les nouvelles séries suivent le protocole HDR.
- Série HDR 3, coucher de soleil, sur les deux boîtiers (5 décembre).

## Pour toutes les séries

- RAW seul, une série par dossier, sans renommer les fichiers.
- Une feuille portant le nom de la série, photographiée en début de série.
- Signaler une série ratée plutôt que la supprimer en silence.
- Les autres validations de la v1 ne demandent pas de photos : la revue de la retouche (#28), l'installateur sur
  un Windows vierge (#33) et l'application en anglais (#37).
