# Avisos de las fuentes ATRAC9 incluidas

- `at9.h`, `at9_encoder.cpp`, `at9_snd0.cpp`, `at9_internal.h`: port C++ de [PS5 AT9 Converter](https://github.com/blackbearreloaded/ps5-at9-converter) v0.1.0 (commit 65be0a1), Copyright (C) 2026 BlackBearReloaded, licencia GPL-3.0-or-later. Se conservan los encabezados SPDX y se incluye el texto completo de GPLv3.
- `at9_tables.h`, `at9_tables.cpp`: tablas de constantes ATRAC9 procedentes de [LibAtrac9](https://github.com/Thealexbarney/LibAtrac9), Copyright (c) 2018 Alex Barney, licencia MIT. El texto de MIT permanece en los archivos fuente.
- `kvag_decoder.h`, `kvag_decoder.cpp` y el puente JNI `themeaudio_jni.cpp` son la capa de integración KVAG/JNI de este módulo.

No se importan los decodificadores MP3/WAV/FLAC de PSGFX ni sus dependencias minimp3/dr_libs: la app entrega directamente el PCM del decodificador KVAG al codificador ATRAC9.
