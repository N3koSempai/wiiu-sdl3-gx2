# Límites de compute en Wii U: duros y pendientes (25-26 dic 2026)

Fuentes: [R700] *R700-Family Instruction Set Architecture* (https://www.amd.com/system/files/TechDocs/R700-Family_Instruction_Set_Architecture.pdf),
[EG] guía ISA de Evergreen, README de `lousyphreak/CafeGLSL` rama `wiiu`. Latte es una R7xx personalizada: lo de las guías no prueba nada en consola.

## Duros (no se van a implementar)
| Límite | Por qué |
|---|---|
| Atomics globales | [R700] §2.6 (págs. 2-14 a 2-16) solo da reducciones locales; CafeGLSL: "Native R700 has no global atomic RMW instruction". Sustituto: varias pasadas de reducción |
| Escribir en la posición de otro hilo en memoria compartida | La LDS es de "escritura del propietario" ([R700] §2.6.2, págs. 2-15/2-16) |
| Barrera y memoria compartida entre hilos de grupos de más de 64 | Sin sincronización de grupo por hardware en R700 (llega en Evergreen: [EG] novedades) |
| Cemu | No ejecuta compute |

## Pendientes (se pueden resolver)
| Límite | Plan |
|---|---|

## Resueltos (25 dic, consola: C18–C22 pasan)
- Draw y dispatch indirectos, también con argumentos escritos por compute (la CPU espera a la GPU).
- Memoria compartida y barrera en grupo de 64, a través del driver.
- Arrays constantes (C23, C24). No era un fallo del compilador: CafeGLSL los deja en la tabla `initialValues` y el
  bloque `__cafe_loose_uniforms`, que carga el driver. Un parche local mueve
  ese bloque al slot 14 para dejar libre `binding = 0`. No se manda PR a CafeGLSL (decisión del responsable).
  El parche cubre las tres etapas y deja el bloque en el slot 14 (C30, C31). Parche: `tools/cafeglsl-wiiu.patch`.
- Storage textures escribibles en los diez formatos que SDL garantiza (C32–C36 añaden RGBA8 SNORM/UINT/INT y RGBA16
  UINT/INT con el mismo parche). Fuera: `R8`, `RG8`, `R16F` (el compilador los admite, pero exigen conversión por GPU).
- Array constante de 256 elementos (C25) y escritura en `RG16F`, `RG32F`, `R32_UINT`, `RGBA32_UINT` (C26–C29).

## Limitación declarada de la plataforma
Datos empaquetados de 8/16 bits escritos por compute: quedan en big-endian. SDL_gpu no lo contempla y el driver no sabe qué hay
en cada palabra, así que no hay opción en el driver (decisión del 25 dic). Ejemplo para el shader en `README-wiiu.md`; va en el PR.

## Sondeado, sin implementar (para después del PR actual)

### Leer lo que el kernel escribe: el chip lo permite (26 dic, consola)
Sonda `examples/compute_rw_probe`, 20 dispatches de 1024 invocaciones por test.

| Test | Qué hace | Solo en orden | `WRITE_ACK` + `WAIT_ACK` |
|---|---|---|---|
| copy | lee un rango, escribe otro | pasa | pasa |
| inplace | `v = v * 3 + 1` | pasa | pasa |
| back | escribe y relee la palabra | falla (96 de 2048 palabras viejas) | pasa |
| chain | 16 veces `v = v + 1` | falla (9 en vez de 16) | pasa |

- La lectura es `READ_MEM` sin caché sobre la región de exportación ([R700] §7.2 lo exige). CafeGLSL ya sabe emitirla
  (la usa en `imageLoad` de gráficos), pero rechaza estos kernels en `native_compute.cpp`.
- La escritura tiene que pedir confirmación y la lectura esperarla: ordenar las instrucciones no basta.
- Hoy sigue dando error al compilar. La sonda usa una copia del compilador con `examples/compute_rw_probe/rw-probe.patch`
  (variable `CAFE_RW_PROBE`); el parche del PR no cambia.

**Probado solo:** buffers, palabras de 32 bits, grupos de 64, cada invocación sus propias palabras, datos iniciales puestos por la
CPU, sin el driver.

**Para implementarlo:** aceptar la lectura en el compilador (también vectores), pedir confirmación solo en los kernels que
releen, tests en `gpu_suite`. En el driver, los buffers ya se copian a la región antes del dispatch (salvo con `cycle`); las
storage textures de lectura y escritura simultánea necesitan trabajo. Falta medir lo que cuesta esperar las confirmaciones.

### Escritura de storage textures por subrecurso (26 dic, consola, a través del driver)
Rama local `gx2-compute-subres` del fork (escenas `S01`–`S14`), sobre el código del PR.

- **Pasan (S01–S09, S11–S13):** mips (también de tamaño no potencia de dos), capas de array, caras de cubemap, un slice de
  textura 3D y `RGBA32F` en capa y mip. En todas, los demás subrecursos quedan intactos.
- **S14, falla:** con un kernel `image3D` solo se escribe el slice 0; los otros 7 conservan su contenido, sin ningún error. SDL_gpu
  contempla escribir el volumen entero. Arreglo probable en el driver: copia intermedia con profundidad y copiar cada slice.
- **S10, no es de compute:** los cube arrays no están soportados (ya en `wut-port`, da error claro al crear la textura), aunque
  `SDL_GPUTextureSupportsFormat` responde que sí.
- **Arreglado el 26 dic:** una textura 3D se escribe como volumen completo, copiando slice a slice (igual que Vulkan y D3D12, donde
  su única capa es la 0). `gpu_suite` `C37`–`C49` pasan en consola.
