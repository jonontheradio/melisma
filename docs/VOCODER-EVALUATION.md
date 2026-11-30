# PSOLA frente al vocoder WORLD

Evaluación de la issue #65. Los números salen de `tests/core/synthesis/VocoderTests.cpp`, ejecutado en Release en un Mac con Apple Silicon:

```bash
./build/release/tests/melisma_tests "[vocoder]"
```

## Método
- **Señal:** vocal sintética ("a", formantes 730 / 1090 / 2440 Hz) a 196 Hz, con un vibrato de ±20 cents, de 1 s de duración.
- **Edición:** se cambia el tono (o los formantes) de la nota y se renderiza con cada motor.
- **Medidas:**
  - **error de tono:** cents medidos con YIN frente al desplazamiento pedido;
  - **nivel:** cambio de RMS frente al original;
  - **espectro:** distancia en dB entre los armónicos de la salida y los de la **misma vocal sintetizada directamente** al tono pedido (o con los formantes realmente desplazados). Cuanto más baja, más se parece a una voz "real" con ese tono o ese timbre;
  - **tiempo:** de render, para 1,2 s de audio.

## Cambio de tono

| Desplazamiento | Motor | Error de tono | Nivel | Espectro | Tiempo |
|---|---|---|---|---|---|
| −1200 c | PSOLA | −1,6 c | +0,56 dB | 3,81 dB | 1 ms |
| −1200 c | vocoder | −1,1 c | +0,52 dB | 4,03 dB | 74 ms |
| −700 c | PSOLA | +0,2 c | +0,02 dB | 2,05 dB | 1 ms |
| −700 c | vocoder | −0,5 c | +0,24 dB | 2,21 dB | 75 ms |
| −200 c | PSOLA | +0,4 c | −0,40 dB | 2,56 dB | 1 ms |
| −200 c | vocoder | −0,2 c | +0,13 dB | 3,52 dB | 77 ms |
| +200 c | PSOLA | +0,7 c | −0,11 dB | 3,45 dB | 1 ms |
| +200 c | vocoder | +0,6 c | −0,07 dB | 6,79 dB | 79 ms |
| +700 c | PSOLA | +0,6 c | −0,03 dB | 6,34 dB | 1 ms |
| +700 c | vocoder | −0,1 c | −0,53 dB | 5,84 dB | 82 ms |
| +1200 c | PSOLA | −0,3 c | −0,48 dB | 4,78 dB | 1 ms |
| +1200 c | vocoder | +0,0 c | −2,26 dB | 5,72 dB | 86 ms |

## Desplazamiento de formantes (vocal a 110 Hz)

| Formantes | PSOLA | Vocoder |
|---|---|---|
| −4 st | 1,52 dB | 4,84 dB |
| +4 st | 1,95 dB | 4,49 dB |

## Conclusiones
1. **Precisión del tono:** los dos motores aciertan (error ≤ 1,6 cents de −1200 a +1200).
2. **Fidelidad espectral con estas vocales:** PSOLA **iguala o supera** al vocoder. Solo a +700 c el vocoder está algo más cerca. En formantes PSOLA es claramente mejor.
3. **Coste:** el vocoder es **~80 veces más lento**. Aun así es unas 15 veces más rápido que el tiempo real, así que es usable en el render en segundo plano.
4. **Lo que esta prueba no mide:** la calidad *percibida* con voces reales (respiración, ruido, el sonido "metálico" de PSOLA en cambios muy grandes). Ahí es donde un vocoder suele ganar, y solo se puede juzgar escuchando.

**Decisión:** PSOLA sigue siendo el motor por defecto. El vocoder queda disponible como opción ("Engine: Vocoder") para compararlos de oído. Si con voces reales resulta mejor en algunos casos, se puede elegir automáticamente según el tamaño del cambio.
