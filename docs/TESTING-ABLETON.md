# Pruebas manuales en Ableton Live

Lo que no pueden cubrir los tests automáticos (`ctest` y pluginval en la CI): el comportamiento dentro de Live. Marca cada punto, en VST3 y en AU.

## Preparación
1. Compila e instala:
   ```bash
   cmake --preset release -DMELISMA_COPY_PLUGIN_AFTER_BUILD=ON && cmake --build --preset release
   ```
2. En Live: *Settings → Plug-Ins →* activa *Use Audio Units v2* y *Use VST3 Plug-In System Folders* y pulsa **Rescan**.
3. Crea una pista de audio con una voz grabada (o arrastra un WAV de voz al arrangement).

## Captura
- [ ] Inserta Melisma en la pista. La ventana dice *"Ready to capture: start playback in the host"*.
- [ ] Pulsa play en Live desde **antes** de que empiece la voz: el estado pasa a *Recording* y el contador de segundos avanza. La voz se oye normal (monitorización).
- [ ] Para Live al terminar la voz: pasa a *Analysing...* y, en unos segundos, aparecen las notas.
- [ ] Con un play/stop muy corto (< 0,25 s), Melisma sigue esperando una toma (no crea una toma vacía).

## Reproducción siguiendo a Live
- [ ] Pulsa play: la voz suena **en su sitio** (alineada con el resto de pistas).
- [ ] Antes y después de la toma se oye la pista tal cual.
- [ ] Mueve una nota en el editor y vuelve a reproducir: se oye el cambio.
- [ ] Salta a otra posición con el cursor de Live: Melisma sigue al transporte.
- [ ] Con un loop activo en Live: suena bien en cada vuelta.
- [ ] El cursor rojo del editor sigue la reproducción de Live.
- [ ] La regla muestra **compases** con el tempo y el compás del proyecto.

## Parámetros y automatización
- [ ] *Original (A/B)* y *Mix* aparecen en la lista de parámetros del dispositivo.
- [ ] Automatizar *Original (A/B)* alterna entre la voz editada y la original.
- [ ] *Mix* en 0 % suena como el original; en 100 %, como lo editado.

## Guardar y abrir
- [ ] Guarda el Live Set, ciérralo y ábrelo: la toma, las notas, las ediciones, la tonalidad y el tamaño de la ventana se conservan, sin volver a analizar.
- [ ] El proyecto funciona en otro ordenador o carpeta (el audio va dentro del Set).
- [ ] Duplica la pista: cada instancia mantiene su propia toma.

## Cambios del motor de audio
- [ ] Cambia la frecuencia de muestreo (44,1 ↔ 48 kHz) con una toma cargada: sigue alineada.
- [ ] Cambia el tamaño de buffer (64 ↔ 2048): sin cortes ni clics.

## Render, congelar y exportar
- [ ] *Freeze* de la pista: el audio congelado incluye las ediciones.
- [ ] *Flatten*: el clip resultante suena editado.
- [ ] *Export Audio/Video*: el archivo incluye las ediciones.
- [ ] **Export...** dentro de Melisma guarda un WAV con la toma editada.

## Varias instancias y estabilidad
- [ ] Tres pistas con Melisma, cada una con su toma: sin interferencias.
- [ ] Abrir y cerrar la ventana durante la reproducción: sin cortes.
- [ ] Una sesión de 10 minutos editando y reproduciendo, sin cuelgues.

Si algo falla, abre un issue con: versión de Live, VST3 o AU, sample rate, buffer y los pasos para reproducirlo.
