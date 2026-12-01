# Cómo publicar una versión

## 1. Preparar
1. Sube la versión en `CMakeLists.txt` (`project(Melisma VERSION x.y.z ...)`).
2. Actualiza `docs/RELEASE-NOTES.md`; es el texto que aparecerá en la release.
3. Haz el PR, espera a que la CI esté en verde y fusiónalo.

## 2. Publicar
```bash
git checkout main && git pull
git tag v0.1.0
git push origin v0.1.0
```
El workflow **Release** comprueba que la etiqueta coincida con la versión del proyecto y luego:
- compila en macOS (binario universal arm64 + x86_64), pasa los tests y crea el `.pkg` y un `.zip`;
- compila en Windows, pasa los tests y crea el instalador `Setup.exe` (Inno Setup) y un `.zip`;
- crea una release en **borrador** con todos los archivos.

Revisa el borrador en GitHub (*Releases*) y pulsa **Publish**.

## 3. Firma y notarización en macOS (opcional)
Sin firmar, macOS pide confirmación al abrir el instalador (clic derecho → Abrir). Para firmar y notarizar hace falta una cuenta de **Apple Developer** (99 $/año) y estos *secrets* en el repositorio (*Settings → Secrets and variables → Actions*):

| Secret | Contenido |
|---|---|
| `MACOS_CERTIFICATES_P12` | Los certificados **Developer ID Application** y **Developer ID Installer** exportados juntos en un `.p12` desde Llaveros, en base64 (`base64 -i certs.p12 \| pbcopy`) |
| `MACOS_CERTIFICATES_PASSWORD` | La contraseña del `.p12` |
| `MACOS_APP_IDENTITY` | `Developer ID Application: Tu Nombre (TEAMID)` |
| `MACOS_INSTALLER_IDENTITY` | `Developer ID Installer: Tu Nombre (TEAMID)` |
| `APPLE_ID` | El Apple ID de la cuenta de desarrollador |
| `APPLE_TEAM_ID` | El Team ID (10 caracteres) |
| `APPLE_APP_PASSWORD` | Una contraseña de app creada en appleid.apple.com |

Con ellos, el workflow firma los plugins y la app (hardened runtime), firma el instalador, lo envía a notarizar y le "grapa" el ticket.

En local se puede hacer lo mismo:
```bash
cmake --preset release-universal && cmake --build --preset release-universal
MELISMA_APP_IDENTITY="Developer ID Application: ..." \
MELISMA_INSTALLER_IDENTITY="Developer ID Installer: ..." \
MELISMA_NOTARY_PROFILE=perfil-de-notarytool \
tools/package-macos.sh build/release-universal 0.1.0 dist
```

## 4. Windows
El instalador no está firmado. Windows SmartScreen puede avisar la primera vez: *Más información → Ejecutar de todas formas*. Firmarlo requiere un certificado de firma de código (Authenticode).
