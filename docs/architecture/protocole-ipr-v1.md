# Envoyer des photos avec IPR v1

Le protocole de drive-photo partage les JPEG exportés depuis IPR. Le contrat complet est
dans `docs/api-v1.md` du dépôt drive-photo (déploiement suivi par son issue #34).
Le parcours d’envoi IPR est suivi dans [#81](https://github.com/KimntexX/IPR/issues/81).

## Authentification et requêtes

Le client envoie `Authorization: Bearer <jeton>` sur HTTPS avec vérification du certificat.
Le jeton, créé sur le site, commence par `dpa_` puis contient 43 caractères base64url.
Les redirections restent sur la même origine. Le logiciel garde le jeton dans le coffre du
système ou, si le coffre est indisponible, en mémoire pour la durée de la session.

| Requête | Réponse |
| --- | --- |
| `GET /api/v1/` | `api_version: 1`, `user: {id, name}`, `token: {name, scopes}` et `limits: {upload_max_bytes, upload_types, page_max, requests_per_minute}`. Le jeton doit avoir la portée `upload`. |
| `GET /api/v1/folders/` | `folders` contient les dossiers visibles. Chaque dossier porte un UUID dans `id`, un `name`, un `owner` avec `id` et `name`, un `web_url` et un booléen `can_upload`. Le sélecteur conserve les dossiers où ce dernier vaut `true`. |
| `POST /api/v1/folders/<uuid>/pictures/` | Formulaire multipart avec `file` (JPEG) et `sha256` (empreinte hexadécimale). La réponse `201` contient un objet `picture` avec un `id` et le `folder` de la photo créée. |

IPR utilise le plafond et le type annoncés par le serveur. Il ignore les champs JSON
supplémentaires et traduit les codes `error.code`. Après une réponse `429`, les requêtes
du jeton sont suspendues pendant le délai `Retry-After`. Un envoi interrompu ou dont la
réponse est incertaine doit être vérifié sur le site. L’API crée une nouvelle photo pour
chaque envoi et le client ne renvoie jamais automatiquement un JPEG.

Chaque photo est exportée une fois en JPEG puis envoyée successivement dans tous les
dossiers cochés du drive choisi. Le fichier temporaire reste disponible jusqu’à la fin
des envois de la photo ou de leur annulation. Une erreur propre à un fichier ou à un
dossier est signalée dans le bilan. Une erreur d’authentification, de réseau ou de débit
interrompt le lot et indique les envois restants.

## Déclarer un service et ajouter un adaptateur

[Le fichier drive-photo](../../services/drive-photo.json) suit
[le schéma IPR v1](../../services/ipr-service-v1.schema.json). Pour un autre serveur IPR v1,
renseigner l’adresse dans les préférences d’envoi ou ajouter un fichier à `services/`
dans le répertoire de configuration d’IPR. Les limites viennent de l’appel de compte.
Les fichiers de service contiennent seulement la configuration publique.

Un nouveau protocole implémente `ExportDestination::Client` et expose un compte, ses
dossiers inscriptibles et l’envoi d’un JPEG avec progression et annulation. Les étapes
d’ajout sont dans [Drives et sources](drives-et-sources.md). Le module
`IprDestination` fournit l’implémentation IPR v1 et le test `exportDestinationsTests`
programme le faux serveur. Le contrôleur d’envoi cadence les exports, et `ImageEditor`
renvoie seulement le résultat de la photo ou d’un membre de la sélection.

Les requêtes, le calcul SHA-256 et l’accès au coffre s’exécutent sur un thread Qt dédié.
IPR utilise le Gestionnaire d’identification Windows, le Trousseau macOS ou Secret Service
sous Linux via libsecret (son portail dans un Flatpak), avec le schéma de `secret-tool`. Le port `qtkeychain-qt6` a été évalué.
Les coffres natifs suffisent à cette étape, sans installer une deuxième chaîne Qt.
