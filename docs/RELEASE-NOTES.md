Primera versión pública de **Melisma**, un editor de voz por notas de código abierto (AGPLv3).

## Qué hace
- **Análisis**: detecta el tono (pYIN), separa la voz en notas y marca los ciclos glotales.
- **Edición nota a nota**: tono, tiempo, duración, deriva, vibrato, formantes, ganancia, transiciones, cortar, unir y silenciar, con deshacer ilimitado.
- **Corrección automática** hacia la escala, y **cuantizado** del tiempo a la rejilla del DAW.
- **Dobles y armonías** generados a partir de la toma.
- **Exportación** de la melodía a MIDI (arrastrando a Ableton) y de la voz editada a WAV.
- **Plugin VST3 / AU** con modo captura para Ableton Live. La toma y las ediciones se guardan en el proyecto.
- Dos motores de síntesis: PSOLA (por defecto) y vocoder WORLD.

## Descargas
- **macOS 11+** (Apple Silicon e Intel): `Melisma-<versión>-macOS.pkg`, con VST3, AU y app. Hay un `.zip` para instalar a mano.
- **Windows 10/11** (64 bits): `Melisma-<versión>-Windows-Setup.exe`, con VST3 y app. Hay un `.zip` para instalar a mano.

Si el instalador no está firmado: en macOS, *Ajustes del Sistema → Privacidad y seguridad → Abrir igualmente*; en Windows, *Más información → Ejecutar de todas formas*.

Manual: [docs/MANUAL.md](https://github.com/jonontheradio/melisma/blob/main/docs/MANUAL.md).

## Limitaciones conocidas
- Solo voces **monofónicas**.
- No hay ARA, porque Ableton Live no lo soporta. Se usa el modo captura.
