# IPR v0.9.154-beta — notes de préversion

État du 29 novembre 2026. Bêta finale : `v0.9.154-beta` sur `dev`. Le ZIP
autonome, son empreinte et ses liens sont donnés avec la préversion
GitHub.

## Masques et retouche

- Le détourage guidé est disponible pour les masques peints ou tracés.
  Le bouton **Affiner** présente un aperçu que l'on peut appliquer ou
  annuler. Dans les préférences avancées, on peut autoriser le modèle
  SAM 2.1 Tiny adapté pour ce calcul.
- La retouche manuelle reste attachée à la photo lorsque sa géométrie
  change. Pour le correcteur et le tampon, le point source suit aussi
  la transformation.
- **Masque d’objet au clic.** Dans Masques, choisir **Objet (IA)**. Dans
  Retouche, **À partir d’un objet (IA)** est disponible pour **Effacer**,
  **Corriger** et **Tampon**. Le clic droit ou Alt+clic exclut une zone.
  Le bouton **Valider** confirme la proposition. La marge se règle sur
  la retouche créée. Le compagnon au format 17 référence le masque
  stocké dans le dossier `.ipr-data` de la photo.

## Assemblage

- Le mode **Fusion HDR** assemble des
  expositions différentes de la même scène. Un DNG conserve le signal
  de la fusion pour reprendre l'exposition dans IPR.
- Le premier rendu du DNG HDR peut écrêter des hautes lumières présentes
  dans le fichier. Réduire l'exposition pour les retrouver.

## Paquet Windows et limites

- La préversion prévoit un ZIP Windows autonome avec les modèles de
  débruitage et de détection. L'autorisation de détection seule ne
  déclenche aucun calcul.
- La sélection travaille sur un aperçu de 2 048 pixels au plus. Le
  masque peut déborder ou omettre de petits détails. Une proposition
  respecte toujours les clics ; si aucune ne le peut, IPR n'en montre
  pas et invite à déplacer un clic ou à peindre la zone. Contrôler le
  résultat à 100 % avant de confirmer une retouche. La qualification
  des contours sur gestes réels et les sélections automatiques de ciel
  et de sujet sont prévues pour la stable.
- Le correcteur assisté peut rester sans effet sur une zone longue et fine.
  Vérifier le rendu et déplacer la source ou reprendre au pinceau si nécessaire.
- Les essais HDR à forte dynamique, le rejet des fantômes dans les scènes
  difficiles et la compatibilité du DNG avec les autres logiciels restent
  à qualifier. La netteté classique est retenue pour cette bêta.

[Matrice de validation](https://github.com/KimntexX/IPR/blob/2ad7986d97f36341e0c610c692e4674c3bf23eab/docs/validation/matrice-validation.md) ·
[Détourage](https://github.com/KimntexX/IPR/issues/41) ·
[Retouche](https://github.com/KimntexX/IPR/issues/28) ·
[Sélection au clic](https://github.com/KimntexX/IPR/issues/43) ·
[Fusion HDR](https://github.com/KimntexX/IPR/issues/42)
