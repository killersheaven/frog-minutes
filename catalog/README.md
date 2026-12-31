# Catalog integration

- recomp.fyi: .recomp.json at the repository root, status in-progress while the initial alpha is private and final checks proceed. Original platform is Android; the official schema accepts this string, but the board's suggested original-system list may require maintainer review. Update status only when the public release is actually live. See https://recomp.fyi/spec.
- Recompa: recompa.pending.json is a schema-valid draft, deliberately not a release asset or active root manifest. Recompa's catalog requires a downloadable Android APK; this alpha instead ships source build kits which generate and sign the executable on the player's own computer. Do not add the recompa topic or submit a misleading installable listing before a game-code-free Android install path exists. See https://recompa.app/sdk/.
- Both manifests name only Killers' Heaven, identify the exact original APK by hash, and do not link to game data.
