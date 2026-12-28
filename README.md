# Nostalgic VU

Medidor analógico VST3 para Windows 10 y 11, de **Nostalgic Plugins**. Mide VU, PPM, dBFS, SPL y reducción de ganancia, con uno o dos medidores.

![Nostalgic VU](imagen.png)

## Descargar el plugin compilado

1. Entra en la pestaña **Actions**.
2. Abre la última compilación en verde de **Compilar VST3**.
3. Abajo, en **Artifacts**, descarga **Nostalgic-VU-Windows**.
4. Descomprime y copia la carpeta `Nostalgic VU.vst3` en `C:\Program Files\Common Files\VST3`.

El uso de cada control está en [LEEME.txt](LEEME.txt).

## Compilar en tu PC

Con CMake 3.22 o más nuevo y Visual Studio 2022:

```
cmake -B build -A x64
cmake --build build --config Release --target NostalgicVU_VST3
```

JUCE 8.0.12 se descarga solo. Las pruebas de medición se compilan agregando `-DNOSTALGIC_PRUEBAS=ON`.

## Créditos

Hecho con [JUCE](https://juce.com). VST es una marca de Steinberg Media Technologies GmbH. Tipografía Michroma, SIL Open Font License 1.1.
