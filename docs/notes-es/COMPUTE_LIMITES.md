# Límites de compute en Wii U: duros y pendientes (25 dic 2026)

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

## A investigar (aplazado el 25 dic)
**Leer lo que el kernel escribe** (`v[i] += 1`, imagen leída y escrita en el mismo dispatch).
- Hoy da error claro al compilar ("in-dispatch export reads ... unsupported"). Alternativa: dos recursos alternados.
- Impacto bajo/medio: molesta sobre todo al portar shaders de PC. No desbloquea histogramas (faltan atomics).
- [R700] §3.4.3 habla de lecturas con `MEM_EXPORT`, pero la tabla del campo `TYPE` las limita a scratch y reduction.
- Primer paso si hace falta: sonda en consola de si el chip lee lo que escribe, antes de tocar CafeGLSL.
