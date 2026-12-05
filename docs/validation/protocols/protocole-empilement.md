# Protocole — Empilement

Version 1 — 5 décembre 2026. Statut : prises à faire. Appliquer le [socle commun](protocole-commun.md).

Ce protocole dit quelles rafales photographier pour valider l'empilement (lot B7, onglet *Assembler*). Il complète le
[rapport de l'empilement](../analyses/analyse-empilement.md) et deux issues :
- [#23](https://github.com/KimntexX/IPR/issues/23), la validation de l'empilement antibruit ;
- [#76](https://github.com/KimntexX/IPR/issues/76), le gain de définition.

L'empilement a été validé sur des rafales du R6 Mark III (dont `6V1A9539`) et sur la Lune. Il manque :
- **une rafale du 60D**, qui bloque la v1 ;
- un vrai sujet mobile, et la Lune au 60D ;
- après la v1, le ciel étoilé.

## Réglages communs

| Réglage | Valeur |
| --- | --- |
| Fichier | RAW seul. |
| Mode | Manuel (M) : ouverture, vitesse et ISO identiques pour toutes les vues. |
| ISO | Assez haut pour que le bruit se voie : c'est lui que la pile doit réduire. 3200 sur le 60D, sauf indication contraire. |
| Mise au point | Faite une fois, puis passée en manuel pour toute la rafale. |
| Lumière | Le jour, ou des poses de 1/50 s et plus longues sous une lampe : sinon, le scintillement à 100 Hz change la luminosité d'une vue à l'autre. |
| Prise | En rafale. Au trépied, lancez-la au retardateur de 2 s ou au téléphone. |
| Nombre de vues | 16, au moins 8. |

**Au début de chaque rafale**, photographiez une feuille où vous avez écrit le nom de la série. La feuille n'entre
pas dans la pile.

## Rafales à prendre

| N° | Série | Boîtier | Prise | Vues | Priorité |
| --- | --- | --- | --- | --- | --- |
| 1 | Scène fixe détaillée | 60D | Trépied, stabilisation coupée, ISO 3200 | 16 | **Bloque la v1** (#23) |
| 2 | La même scène, à main levée | 60D | Rafale tenue en main, stabilisation activée, ISO 3200 | 16 | **Bloque la v1** (#23) |
| 3 | Sujet mobile | R6 Mark III | Trépied, une scène fixe traversée par un sujet qui bouge : passants, feuillage, eau | 16 | Confort (#23) |
| 4 | Lune | 60D | Trépied, Sigma 70-200 à 200 mm, f/8, ISO 400 à 1000, au 1/250 s environ | 50 ou plus | Confort (#23) |
| 5 | Ciel étoilé | R6 Mark III | Trépied, RF 24-105 à 24 mm, f/2,8, ISO 3200, poses de 10 s, par nuit claire et sans lune | 20 à 30, puis 10 noirs | Après la v1 (#76) |

**Une bonne scène fixe (séries 1 et 2)** mêle :
- des détails fins : feuillage immobile, brique, texte imprimé, tissu ;
- des ombres profondes, où le bruit se voit le plus ;
- un aplat lisse, mur ou ciel uniforme ;
- de la profondeur, pour que le recalage ne soit pas trivial.

Évitez ce qui bouge : arbres dans le vent, eau, passants.

**Les noirs de la série 5** se prennent juste après les étoiles, avec les mêmes réglages, bouchon fermé. Ils
mesurent le signal du capteur seul.

## Rangement

Une rafale par dossier, sous `tests/image/empilement/` :

```text
tests/image/empilement/
  60d-1-fixe/   60d-2-main-levee/   r6iii-3-mobile/   60d-4-lune/   r6iii-5-etoiles/
```

Les noirs de la série 5 vont dans un sous-dossier `noirs`. Signalez une rafale ratée (vent, lumière qui change,
appareil bougé au trépied) : elle sera mise de côté.

## Analyse

Chaque rafale est empilée comme dans l'application. Elle est mesurée par l'outil `iprStackAudit`
([tests/stack_audit.cpp](../../../tests/stack_audit.cpp)), comme les rafales du rapport :
- la baisse du bruit sur les aplats ;
- la définition, par la méthode des demi-piles indépendantes ;
- le recalage ;
- les zones mobiles écartées.

Les preuves JSON sont versionnées sous `docs/validation/raw/`, puis l'utilisateur fait une revue visuelle. Un
protocole prêt n'est pas une validation.
