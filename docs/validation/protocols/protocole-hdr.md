# Protocole — Fusion HDR

Version 1 — 5 décembre 2026. Statut : série 3 prise le 5 décembre 2026, les autres à faire. Appliquer le [socle commun](protocole-commun.md).

Ce protocole dit quelles séries photographier pour valider la fusion HDR (lot B9, onglet *Assembler*). Il complète le
[rapport de la fusion HDR](../../architecture/fusion-hdr.md) (§7, §9 et §10) et l'[issue #42](https://github.com/KimntexX/IPR/issues/42).
Les séries servent à trois paliers :

- **H0 et H2, fort contraste :** des zones restent écrêtées dans toutes les vues sauf la plus sombre. On mesure la
  linéarité, la dynamique gagnée et le bruit des ombres.
- **H3, main levée :** IPR doit recaler les vues entre elles.
- **H4, sujet mobile :** IPR doit éviter les dédoublements, sans rejeter à tort une scène immobile.

Les sept séries du 60D du 13 novembre ont montré deux pièges, à éviter cette fois :
- **la lumière artificielle scintille à 100 Hz** : les poses courtes n'en saisissent qu'une partie, et la fusion ne
  peut pas le corriger ;
- **le trépied avait bougé** de 24 pixels entre les vues.

## Réglages communs

| Réglage | Valeur |
| --- | --- |
| Fichier | RAW seul (CR3 sur le R6 Mark III, CR2 sur le 60D). Pas le mode HDR du boîtier, qui produit un JPEG. |
| Mode | Manuel (M) : ouverture et ISO fixes, seule la vitesse change. |
| Ouverture | f/8, la même pour toute la série. |
| ISO | 100 au trépied. À main levée, la plus basse qui garde une vitesse assez rapide, la même pour toute la série. |
| Mise au point | Faite une fois, puis passée en manuel pour toute la série. |
| Obturateur | Mécanique sur le R6 Mark III. L'obturateur électronique crée des bandes sous une lumière qui scintille. |
| Stabilisation | Coupée au trépied, activée à main levée. |
| Lumière | Le jour seulement. Sous une lampe, des poses de 1/50 s ou plus longues pour toutes les vues. |
| Déclenchement | Au trépied : retardateur de 2 s ou téléphone, pour ne pas toucher l'appareil. |

**L'écart entre les vues : 2 IL**, soit 4 fois moins ou plus de lumière d'une vue à la suivante. Pour 5 vues :
−4, −2, 0, +2 et +4 IL autour de la pose normale. Exemple à f/8 : 1/1000, 1/250, 1/60, 1/15 et 1/4 s.

**Contrôle sur l'écran, avant de passer à la série suivante :**
- la vue la plus sombre ne clignote pas en alerte de hautes lumières, sauf sur le soleil ou une lampe ;
- dans la vue la plus claire, l'histogramme ne s'entasse pas à gauche : les ombres sont lisibles.

Si l'un des deux manque, élargissez l'écart de 1 IL de chaque côté et refaites la série.

## Prendre une série

**Au trépied, sur le R6 Mark III.** Utilisez le bracketing d'exposition automatique (AEB) en rafale : il enchaîne
les vues sans toucher l'appareil. Réglez-le sur 5 vues à 2 IL d'écart si le menu le propose. Sinon, en mode M,
changez la vitesse à la main entre les vues, au téléphone pour ne pas bouger l'appareil.

**Au trépied, sur le 60D.** Son bracketing automatique ne fait que 3 vues, à ±2 IL au plus. Pour 5 vues, réglez la
vitesse à la main en mode M, déclenchement au retardateur de 2 s.

**Deux vues par pas au trépied.** Prenez chaque exposition deux fois de suite, soit 10 photos pour 5 pas. L'audit
mesure le bruit en comparant deux fusions faites chacune d'une des deux vues. Avec une seule vue par pas, le bruit
ne se mesure pas.

**À main levée.** Le bracketing automatique en rafale rapide, sans changer de cadrage, avec une seule vue par pas : 5
vues sur le R6 Mark III, 3 sur le 60D. Gardez une vitesse assez rapide pour la vue la plus longue, au besoin en
réduisant l'écart à 1,5 IL ou en montant l'ISO pour toute la série.

**Au début de chaque série**, photographiez une feuille où vous avez écrit le nom de la série. Les séries ne se
mélangent pas, et la feuille n'entre pas dans la fusion.

## Séries à prendre

| N° | Série | Où, quoi | R6 Mark III | 60D | Palier |
| --- | --- | --- | --- | --- | --- |
| 1 | Extérieur contrasté | Façade au soleil avec une ombre profonde (porche, dessous de pont, ruelle), sans mouvement | 5 pas × 2 = 10 | 5 pas × 2 = 10 | H0, H2 |
| 2 | Intérieur avec fenêtre | Pièce sans lampe allumée, fenêtre ensoleillée dans le cadre, détails visibles dehors | 10 | 10 | H0, H2 |
| 3 | Coucher de soleil | Soleil juste au-dessus de l'horizon ou juste couché, premier plan sombre | 10 | 10 | H0, H2 |
| 4 | Main levée, extérieur | Comme la série 1, sans trépied | 5 | 3 | H3 |
| 5 | Main levée, intérieur | Comme la série 2, sans trépied | 5 | 3 | H3 |
| 6 | Sujet mobile | Au trépied : feuillage dans le vent, passants, eau qui coule, ou nuages rapides | 5 | 5 | H4 |

Total : 45 photos pour le R6 Mark III, 41 pour le 60D. Les séries 1 à 3 sont prioritaires. Si le temps manque,
faites-les d'abord sur le R6 Mark III.

**Série 3, prise le 5 décembre 2026** à f/8 et à f/4 sur les deux boîtiers, au trépied mais déclenchée à la main
(rapport, §10). L'appareil a bougé à chaque pression, jusqu'à 247 pixels, et la lumière baissait : elle valide le
recalage, pas le bruit ni la linéarité. Ne pas la refaire ; le retardateur ou le téléphone sont indispensables
pour les séries 1 et 2, qui mesureront le bruit et la linéarité sous une lumière stable.

## Référence Lightroom

Sur une des séries 1 à 3 du R6 Mark III, Lightroom sert de repère, en boîte noire et jamais comme cible :

1. Sélectionnez les vues de la série, une seule par pas, puis **Photo > Fusion de photos > HDR**.
2. Options : **Alignement automatique** coché, **Paramètres automatiques** décoché, **Suppression des fantômes** sur
   **Aucune**. Gardez le DNG créé tel quel.
3. Sur ce DNG, réinitialisez le développement, choisissez **Camera Neutral**, et mettez netteté, réduction du bruit
   et réglages créatifs à zéro.
4. Exportez en **TIFF RGB 16 bits, sRGB, taille native**, sans netteté de sortie.

Gardez le DNG et le TIFF avec la série.

## Rangement

Une série par dossier, sous `tests/image/hdr/`, au nom du boîtier et du numéro de la série :

```text
tests/image/hdr/
  r6iii-1-exterieur/   r6iii-2-interieur/   r6iii-3-coucher/
  r6iii-4-main-exterieur/   r6iii-5-main-interieur/   r6iii-6-mobile/
  60d-1-exterieur/   60d-2-interieur/   60d-3-coucher/
  60d-4-main-exterieur/   60d-5-main-interieur/   60d-6-mobile/
```

Les RAW restent tels quels, sans export. Le DNG et le TIFF de Lightroom vont dans le dossier de leur série.
Signalez une série ratée ou un problème (vent, lumière qui change, passant dans une série fixe) : elle sera mise de
côté, pas analysée à tort.

## Analyse

Chaque série est fusionnée comme dans l'application par l'outil `iprHdrAudit` ([tests/hdr_audit.cpp](../../../tests/hdr_audit.cpp)),
avec le rejet des fantômes, puis en gardant toutes les vues. Les mesures sont les mêmes que pour les séries de
novembre :
- les expositions mesurées contre les données EXIF ;
- la linéarité ;
- le bruit des ombres et des tons moyens ;
- la part d'échantillons rejetés à tort comme fantômes.

Les preuves JSON sont versionnées sous `docs/validation/raw/`, et le [rapport](../../architecture/fusion-hdr.md)
les interprète. Un protocole prêt n'est pas une validation : le mode HDR reste partiellement validé jusqu'à ces
mesures et à la revue visuelle de l'utilisateur.
