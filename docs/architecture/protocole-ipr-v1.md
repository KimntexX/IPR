# Protocole IPR v1

IPR accède aux dossiers d’un serveur compatible avec l’API v1 de drive-photo. Le serveur
authentifie chaque requête HTTPS via `Authorization: Bearer <jeton>`. Le jeton, créé sur
le site, commence par `dpa_` puis contient 43 caractères base64url. Le certificat HTTPS doit
être valide. Les redirections restent sur la même origine. IPR contrôle aussi l’origine
et le préfixe de l’API pour les URL fournies par le serveur.

## Lecture

| Requête | Réponse |
| --- | --- |
| `GET /api/v1/` | `api_version: 1`, `user: {id, name}`, `token: {name, scopes}` et `limits: {page_max, requests_per_minute, upload_max_bytes, upload_types}`. |
| `GET /api/v1/folders/` | `folders` contient les dossiers visibles. Chaque dossier porte un UUID dans `id`, un `name`, un `owner` avec `id` et `name`, et un booléen `can_upload`. |
| `GET /api/v1/folders/<uuid>/pictures/?offset=0&limit=200` | `pictures` contient les photos de cette page. `next` indique l’URL de la page suivante ou vaut `null`. |
| `GET /api/v1/pictures/<id>/<kind>/` | Corps binaire de `Content-Length` octets. `original` conserve le fichier téléversé. `thumbnail` fournit la vignette du ruban. |

Chaque photo possède un `id` entier positif, un `name`, un `folder` égal à l’UUID du dossier
et un objet `files`. Chaque fichier présent (`original`, `jpeg`, `display`, `thumbnail`)
est décrit par `url` et `name`. IPR utilise seulement l’original et la vignette pour
l’ouverture et ignore les champs supplémentaires. L’identité de la photo reste stable
lorsqu’elle est renommée.

Les erreurs HTTP utilisent `{"error":{"code":"…","message":"…"}}`. IPR trouve le message
traduit à partir du code. Pour une réponse sans code reconnu, il indique l’échec sans
afficher le corps de la réponse. Après un HTTP 429, les nouvelles requêtes attendent
l’échéance `Retry-After` avant de pouvoir être relancées manuellement.

Le contrat complet est défini par `docs/api-v1.md` dans le dépôt de drive-photo. Son
déploiement est suivi par l’issue drive-photo #34. Les extensions d’export relèvent de
[#81](https://github.com/KimntexX/IPR/issues/81) et le parcours de lecture de
[#85](https://github.com/KimntexX/IPR/issues/85).

## Ajouter un service

Le fichier livré [services/drive-photo.json](../../services/drive-photo.json) suit
[le schéma](../../services/ipr-service-v1.schema.json). Pour un autre serveur IPR v1,
saisir son adresse dans le panneau Sources, ou déposer un fichier de même structure
dans le sous-dossier `services` du répertoire de configuration de l’application.
Les limites proviennent de la réponse du service. Ce fichier ne contient aucun jeton.

Pour un autre protocole, prévoir un adaptateur qui expose un compte, des dossiers,
des pages et des téléchargements par l’intermédiaire du module `src/remote`.
Réutiliser le ruban et le cache local. Ajouter des tests de contrat propres au
protocole avant de le déclarer dans un fichier de service.

IPR utilise le Gestionnaire d’identification Windows, le Trousseau macOS ou
Secret Service sous Linux via la commande système facultative `secret-tool`.
Le port `qtkeychain-qt6` a été évalué. Il ajouterait sa chaîne de dépendances Qt
au vcpkg du projet pour une fonction assurée par les coffres du système. Sur un
poste sans coffre disponible, IPR garde le jeton en mémoire pour la session.
Les appels réseau et les écritures de fichiers s’exécutent sur un seul thread Qt
dédié. Aucun moteur RAW ni pool de calcul supplémentaire n’est nécessaire.
