# Manual de Melisma

Melisma es un editor de voz por notas: detecta las notas de una voz monofónica y te deja cambiar su tono, su timing, su vibrato y su timbre nota a nota. También corrige la afinación automáticamente y genera dobles, armonías y MIDI a partir de la toma.

![Editor de Melisma](screenshot.png)

## 1. Instalación

### macOS (11 o posterior, Apple Silicon e Intel)
1. Descarga `Melisma-<versión>-macOS.pkg` de la página de [Releases](https://github.com/jonontheradio/melisma/releases).
2. Ábrelo y elige qué instalar:
   - **VST3**, para Ableton Live;
   - **Audio Unit**, para Logic y GarageBand;
   - **la app independiente**.
3. Si macOS bloquea el instalador por ser de un desarrollador no identificado, ve a *Ajustes del Sistema → Privacidad y seguridad* y pulsa **Abrir igualmente**. Solo ocurre con las versiones no firmadas.

### Windows (10 u 11, 64 bits)
1. Descarga `Melisma-<versión>-Windows-Setup.exe`.
2. Ejecútalo. El VST3 se instala en `C:\Program Files\Common Files\VST3`, la carpeta estándar.

### Ableton Live
1. *Settings → Plug-Ins*. Activa **Use VST3 Plug-In System Folders** (y, en Mac, **Use Audio Units v2** si quieres el AU) y pulsa **Rescan**.
2. Melisma aparece en *Plug-Ins → VST3 → Melisma*.

## 2. Flujo de trabajo en Ableton (modo captura)

Melisma se inserta como un efecto en la pista de la voz. El audio entra por la pista, Melisma lo graba y, a partir de ese momento, devuelve la voz editada por la misma pista.

1. **Inserta Melisma** en la pista de audio de la voz. La ventana dice *Ready to capture*.
2. **Pulsa play en Live** desde antes de que empiece la voz. Melisma graba lo que suena en la pista (lo oyes normal mientras tanto).
3. **Para Live** cuando acabe la voz. Melisma analiza la toma, tarda unos segundos, y aparecen las notas.
4. **Edita.** Cada vez que reproduces, Melisma suena en su sitio, alineado con el resto del proyecto. Antes y después de la toma, la pista suena tal cual.
5. Para grabar otra toma, pulsa **Capture**.

> Graba la toma entera de una vez, de principio a fin. Si mueves el clip de audio en Live después de capturar, vuelve a capturar.

La toma, el análisis y todas las ediciones se **guardan dentro del proyecto de Live**: al abrir el proyecto todo sigue ahí.

### Fuera de un DAW
La app independiente (o el plugin con **Open**) abre archivos WAV, AIFF o FLAC (en Mac, al arrastrarlos, también MP3 y M4A). También puedes arrastrar el archivo a la ventana. Se reproduce con la barra espaciadora.

## 3. La ventana

| Zona | Qué hay |
|---|---|
| **Cabecera** | Capture, Open, transporte (play, loop, A/B), estado, deshacer/rehacer, ajustar vista, MIDI y Export |
| **Barra de herramientas** | Las 7 herramientas, el ajuste de tono, la tonalidad (tónica, escala, Detect), el A4 de referencia y el motor de síntesis |
| **Piano roll** | Las notas ("blobs") sobre un teclado. El grosor de cada blob sigue el volumen; la línea blanca es el tono real, con tus ediciones aplicadas |
| **Panel lateral** | *Note*: los valores de la nota seleccionada. Debajo, las pestañas *Correction* y *Voices* |

### Moverse
- **Rueda**: desplazar. **Mayús + rueda**: horizontal.
- **Cmd/Ctrl + rueda**: zoom en el tiempo. **Alt + rueda**: zoom en el tono.
- **Pellizco** en el trackpad: zoom.
- Clic en la **regla**: mover el cursor de reproducción.
- **Ajustar vista** (icono de cuatro esquinas): ver toda la toma.

## 4. Herramientas

| Tecla | Herramienta | Arrastrar arriba/abajo sobre una nota... |
|---|---|---|
| **1** | Tono / tiempo | Mueve el tono (según el ajuste). Con **Cmd/Ctrl** la mueve en el tiempo; desde los **bordes** la alarga o la acorta |
| **2** | Deriva | Aplana (abajo) o exagera (arriba) las desviaciones lentas de afinación dentro de la nota |
| **3** | Vibrato | Reduce o amplía el vibrato |
| **4** | Formantes | Cambia el timbre sin cambiar el tono (más oscuro o más brillante) |
| **5** | Ganancia | Volumen de la nota |
| **6** | Transición | Duración del paso desde la nota anterior (más largo = portamento) |
| **7** | Cortar | Clic dentro de una nota para dividirla en dos |

Otras acciones:

| Atajo | Acción |
|---|---|
| Clic / arrastrar en vacío | Seleccionar / selección por rectángulo |
| **Mayús + clic** | Añadir o quitar de la selección |
| **Cmd/Ctrl + A** | Seleccionar todo |
| **↑ / ↓** | Subir o bajar un semitono (**Mayús**: 10 cents) |
| **J** | Unir la nota seleccionada con la siguiente |
| **M** | Silenciar / activar |
| **Cmd/Ctrl + Z**, **Cmd/Ctrl + Mayús + Z** | Deshacer, rehacer |
| **Esc** | Cancelar el arrastre o vaciar la selección |
| **Espacio** | Reproducir / parar (fuera de Live) |

**Ajuste de tono** (*Snap*): *semitone* encaja en semitonos, *scale* en las notas de la escala elegida y *free* es libre (en cents).

## 5. Panel *Note*
Muestra la nota seleccionada: el tono detectado y su desviación, el inicio y la duración. Los deslizadores cambian **todas las notas seleccionadas** a la vez, y cada arrastre se deshace en un paso. Doble clic en un deslizador para volver al valor original.

## 6. Corrección automática (*Correction*)
Primero elige la tonalidad en la barra: tónica y escala, o **Detect** para que la deduzca de las notas.

- **Pitch**: cuánto se acerca el centro de cada nota a la nota de la escala más cercana. El 100 % es afinación exacta; entre el 50 y el 80 % suena natural.
- **Drift**: cuánto se aplanan las desviaciones lentas dentro de la nota. El **vibrato se conserva**.
- **Correct** lo aplica a las notas seleccionadas, o a todas si no hay ninguna.
- **Time** + **Quantize**: lleva el inicio de cada nota hacia la rejilla de tempo de Live (de 1/4 a 1/32), en la proporción indicada. Las notas largas van a la rejilla, los adornos cortos se recolocan entre ellas y las notas ligadas siguen ligadas: se estiran o acortan lo justo. Las notas separadas conservan su duración.

Las dos son **absolutas**: siempre parten de cómo se cantó. Aplicarlas otra vez con el mismo valor da el mismo resultado, y se deshacen en un paso.

## 7. Dobles y armonías (*Voices*)
Dos voces extra generadas a partir de la toma, que se mezclan en estéreo.
- **Double**: la misma melodía con pequeñas variaciones de tono y un retardo que cambia lentamente, como una segunda toma.
- **3rd / 4th / 5th / 6th / Octave above/below**: armonías **dentro de la tonalidad** elegida. Una tercera será mayor o menor según toque.
- Cada voz tiene **nivel** y **panorama**.

Las voces siguen tus ediciones: si corriges una nota, sus armonías también cambian. Tardan un momento en recalcularse ("Rendering voices...").

## 8. Exportar
- **MIDI**: **arrastra** el botón a una pista MIDI de Live para crear un clip con la melodía (al tempo del proyecto y en su sitio dentro del compás), o haz **clic** para guardar un `.mid`. La velocidad de cada nota sigue su volumen.
- **Export**: guarda la voz editada como WAV de 24 bits.

## 9. Sonido
- **A/B**: escucha el original para comparar. También es un parámetro automatizable (*Original (A/B)*).
- **Mix**: mezcla la voz editada con la original (parámetro automatizable).
- **Engine**:
  - **PSOLA** (por defecto) es rápido y muy natural.
  - **Vocoder** (WORLD) es una alternativa para cambios grandes de tono o de formantes. Es más lento.
- **A4**: la afinación de referencia (415–466 Hz), por si el tema no está en 440.

## 10. Problemas frecuentes

| Síntoma | Solución |
|---|---|
| Live no muestra Melisma | Activa las carpetas de sistema de VST3 (o el AU) en *Settings → Plug-Ins* y pulsa **Rescan** |
| No captura nada | La pista debe tener audio y Live debe estar **reproduciendo**. Si el estado dice *Open a file, or press Capture*, pulsa **Capture** |
| La voz suena desplazada | Se ha movido el clip después de capturar: pulsa **Capture** y graba otra vez |
| Una nota está mal cortada | Usa **Cortar** (7) y **J** para unir |
| Suena metálico en cambios grandes | Prueba el motor **Vocoder**, o mueve también los **formantes** en sentido contrario |
| Notas que no deberían estar (respiraciones, ruido) | Selecciónalas y pulsa **M** |

Melisma trabaja con voces **monofónicas** (una sola nota a la vez).
