# Bugs reales del driver SDL_gpu/GX2 que salieron de los ejemplos públicos

Encontrados al ejecutar los 35 ejemplos de SDL_gpu_examples (18 dic 2026) y ya corregidos. La tabla de resultados está en `docs/COMPATIBILITY.md` (inglés).

1. Liberar un shader justo después de crear el pipeline (lo hace casi todo el código SDL_gpu) dejaba al pipeline apuntando a memoria liberada → cuelgue. Ahora hay contador de referencias.
2. `SDL_PushGPUVertexUniformData` antes de enlazar el pipeline se descartaba. SDL lo permite; ahora se guarda.
3. Declarar más uniform buffers/samplers de los que el shader usa se rechazaba. Es válido en SDL_gpu; ahora se tolera con un aviso.
4. Usar un objeto NULL tras fallar su creación (p. ej. una textura con uso de compute) tumbaba la app. Ahora se registra un error y se ignora.
5. Un segundo `SDL_CreateWindow` "normal" fallaba al reclamarlo; ahora se asigna a la otra pantalla.
6. `Blit` y `GenerateMipmaps` desde texturas array, 3D y cubo no existían.
