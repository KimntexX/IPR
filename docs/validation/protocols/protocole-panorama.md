# Protocole — Panorama

Version 1 — 5 décembre 2026. Statut : prises à faire. Appliquer le [socle commun](protocole-commun.md).

Ce protocole dit quelles séries photographier pour valider le panorama (lot B8, onglet *Assembler*). Il complète le
[rapport du panorama](../analyses/analyse-panorama.md) et l'[issue #25](https://github.com/KimntexX/IPR/issues/25).
L'assemblage a été validé sur des séries du 60D prises à main levée, en horizontal et sur deux rangées. Il manque,
et cela bloque la v1 :
- **un vrai panorama vertical**, que seules des séries simulées ont couvert ;
- **une série du R6 Mark III**, en plein format.

## Réglages communs

| Réglage | Valeur |
| --- | --- |
| Fichier | RAW seul. |
| Mode | Manuel (M) : ouverture, vitesse et ISO identiques pour toutes les vues. Réglez l'exposition sur la partie la plus claire du panorama. |
| Ouverture | f/8. |
| ISO | 100 au trépied ; à main levée, le plus bas qui garde une vitesse sans flou de bougé. |
| Mise au point | Faite une fois, sur le sujet principal, puis passée en manuel. |
| Focale | La même pour toute la série. |
| Recouvrement | Un tiers à la moitié de l'image entre deux vues voisines. |
| Rotation | Tournez l'appareil autour de l'objectif, pas autour de vous. Au trépied, gardez la rotule de niveau. |

**Au début de chaque série**, photographiez une feuille où vous avez écrit le nom de la série. La feuille n'entre
pas dans l'assemblage.

## Séries à prendre

| N° | Série | Boîtier et objectif | Prise | Vues | Priorité |
| --- | --- | --- | --- | --- | --- |
| 1 | Horizontal, paysage | R6 Mark III, RF 24-105 à 24 ou 35 mm | Trépied, appareil tenu en vertical, de gauche à droite | 5 à 7 | **Bloque la v1** |
| 2 | Vertical, sujet haut | R6 Mark III, RF 24-105 à 24 ou 35 mm | Trépied, appareil tenu en horizontal, de bas en haut | 3 à 5 | **Bloque la v1** |
| 3 | Vertical, à main levée | R6 Mark III, même sujet que la série 2 | Main levée, de bas en haut | 3 à 5 | **Bloque la v1** |
| 4 | Vertical | 60D, même sujet si possible | Trépied, de bas en haut | 3 à 5 | Confort |
| 5 | Premier plan proche | R6 Mark III | Main levée, un objet à moins de 3 m devant un fond lointain | 5 | Confort : parallaxe |
| 6 | Sol et végétation aux bords | R6 Mark III | Trépied, un champ, une pelouse ou une haie en bas du cadre | 5 à 7 | Confort : remplissage des bords |

**Le sujet vertical (séries 2 à 4)** doit être plus haut que large et détaillé sur toute sa hauteur : clocher, tour,
grand arbre, cascade, façade vue de près. Commencez par le bas, sol compris : IPR aligne le panorama sur le bas de
l'image. Incluez assez de ciel ou de toit au-dessus du sujet.

**Le paysage (série 1)** comprend du sol, un horizon et du ciel, avec des détails jusque dans les bords des vues.

## Rangement

Une série par dossier, sous `tests/image/panorama/` :

```text
tests/image/panorama/
  r6iii-1-horizontal/   r6iii-2-vertical/   r6iii-3-vertical-main/
  60d-4-vertical/   r6iii-5-premier-plan/   r6iii-6-bords/
```

Signalez une série ratée (passant dans le recouvrement, lumière qui change, oubli d'une vue) : elle sera mise de côté.

## Analyse

Chaque série est assemblée comme dans l'application, puis mesurée par l'outil `iprPanoramaAudit`
([tests/panorama_audit.cpp](../../../tests/panorama_audit.cpp)), comme les séries du rapport :
- les paires reconnues ;
- l'erreur de recalage dans les recouvrements ;
- la projection choisie ;
- l'alignement sur le bas ;
- les bords remplis ou recadrés.

Les preuves JSON sont versionnées sous `docs/validation/raw/`, puis l'utilisateur fait une revue visuelle. Un
protocole prêt n'est pas une validation.
