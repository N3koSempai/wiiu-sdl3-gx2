# storage_read

Prueba autocomprobada de storage buffers y storage textures de solo lectura (vertex y fragment) en el driver GX2.
Seis pruebas, cada una con una barra verde (pasa), roja (falla) o amarilla (no verificable, p. ej. en Cemu).

| Prueba | Qué comprueba |
|---|---|
| T1 | vertex shader que lee un storage buffer (vertex pulling) |
| T2 | fragment shader que lee una tabla de 8 colores |
| T3 | storage texture de solo lectura (`texelFetch`) |
| T4 | actualizar la tabla y volver a leer |
| T5 | readback GPU a CPU |
| T6 | sampler y storage buffer a la vez |

Resultado: 6/6 en consola real. Cemu solo valida T3 y T5 (no ejecuta lecturas de storage buffer).

## Origen de los shaders precompilados

`pull_gsh.h`, `bars_gsh.h`, `fetch_gsh.h` y `mixed_gsh.h` (y `shaders/out/*.gsh`) ya estan generados y versionados: **para
compilar la app no hace falta el fork**. Para regenerarlos:

1. `tools/build-cafeglsl-wiiu.sh` (fork `wiiu` de CafeGLSL, commit fijado).
2. `GLSLCOMPILER=<ruta al glslcompiler del fork> ./build_shaders.sh`

Se generaron con el fork en el commit `dcb241d`, glslang, SPIRV-Cross `--version 430` y `--uniform-mode block`.
Las lecturas de storage buffer requieren el driver GX2 de la rama `wut-port` de SDL (ver `docs/SHADERS.md`).
