# Ouvrir des photos depuis une source distante

*[Français](sources-distantes.md) | [English](sources-distantes_en.md)*

1. Sur le site, ouvrez votre profil puis **Applications**. Créez un jeton de lecture
   et copiez l’adresse du serveur.
2. Dans IPR, ouvrez **Fichier → Sources distantes**. Renseignez l’adresse HTTPS et
   le jeton, puis choisissez **Connecter**. Le serveur drive-photo est proposé d’emblée.
3. Choisissez un compte puis un dossier. IPR affiche les vignettes dans le ruban.
   Cliquez sur une photo pour télécharger et ouvrir l’original. Le bouton
   **Annuler le téléchargement** interrompt ce transfert.
4. Si le serveur est injoignable, sélectionnez un compte puis un dossier déjà
   consulté. Vous pouvez ouvrir les originaux encore en cache.

Dans **Préférences → Interface**, ajustez la taille maximale du cache distant.
IPR évince les images les plus anciennes pour libérer de l’espace. Les retouches
restent sur l’ordinateur dans le fichier compagnon `.ipr` et ses actifs `.ipr-data`.
Si l’original est retéléchargé, IPR retrouve ce compagnon.

Pour supprimer un compte, utilisez **Retirer le compte** dans IPR. Pour invalider
le jeton, révoquez-le dans **Applications** sur le site. Si l’accès a expiré,
créez un autre jeton et connectez le même compte pour le remplacer.
