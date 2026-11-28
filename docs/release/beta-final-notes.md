# IPR v0.9.X-beta — notes de préversion

Brouillon du 28 novembre 2026. Le numéro de patch, le SHA livré et les
liens de téléchargement seront ajoutés après la recette du paquet.

## Masques et retouche

- Le détourage guidé est disponible pour les masques peints ou tracés.
  Le bouton **Affiner** présente un aperçu que l'on peut appliquer ou
  annuler. Dans les préférences avancées, on peut autoriser le modèle
  SAM 2.1 Tiny adapté pour ce calcul.
- La retouche manuelle reste attachée à la photo lorsque sa géométrie
  change. Pour le correcteur et le tampon, le point source suit aussi
  la transformation.
- **B6, à confirmer sur le paquet final.** Créer un masque par clics
  positifs et négatifs, puis le réutiliser pour Effacer ou Corriger.
  Vérifier l'aperçu et la marge avant de confirmer.

## Assemblage

- **B9, à confirmer sur le paquet final.** Le mode Fusion HDR assemble des
  expositions différentes de la même scène. Un DNG conserve le signal
  de la fusion pour reprendre l'exposition dans IPR.
- Le premier rendu du DNG HDR peut écrêter des hautes lumières présentes
  dans le fichier. Réduire l'exposition pour les retrouver.

## Paquet Windows et limites

- La préversion prévoit un ZIP Windows autonome avec les modèles de
  débruitage et de détection. L'autorisation de détection seule ne
  déclenche aucun calcul.
- La sélection peut déborder ou omettre de petits détails. Contrôler
  le résultat à 100 % avant de confirmer une retouche. La qualification
  des contours sur gestes réels et les sélections automatiques de ciel
  et de sujet sont prévues pour la stable.
- Les essais HDR à forte dynamique, le rejet des fantômes dans les scènes
  difficiles et la compatibilité du DNG avec les autres logiciels restent
  à qualifier. La netteté classique est retenue pour cette bêta.

[Matrice de validation](../validation/matrice-validation.md) ·
[Détourage](https://github.com/KimntexX/IPR/issues/41) ·
[Retouche](https://github.com/KimntexX/IPR/issues/28) ·
[Fusion HDR](https://github.com/KimntexX/IPR/issues/42)
