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
| Datos empaquetados de 8/16 bits en big-endian | Invertir los bytes en el shader; valorar una property del buffer en el driver |
| Un kernel no lee lo que escribe | Investigar: [R700] §3.4.3 habla de lecturas con `MEM_EXPORT`, pero la tabla del campo `TYPE` las limita a scratch y reduction. Requiere tocar CafeGLSL y probar en consola |

## Resueltos (25 dic, consola: C18–C22 pasan)
- Draw y dispatch indirectos, también con argumentos escritos por compute (la CPU espera a la GPU).
- Memoria compartida y barrera en grupo de 64, a través del driver.
- Arrays constantes (C23, C24). No era un fallo del compilador: CafeGLSL los deja en la tabla `initialValues` y el
  bloque `__cafe_loose_uniforms`, que carga el driver. Un parche local (`tools/cafeglsl-wiiu-compute-slot.patch`) mueve
  ese bloque al slot 14 en compute para dejar libre `binding = 0`. No se manda PR a CafeGLSL (decisión del responsable).
  En vertex/fragment el driver también carga la tabla (C30), pero el parche no los cubre: un array constante y un uniform
  en `binding = 0` no compilan juntos ahí.
- Array constante de 256 elementos (C25) y escritura en `RG16F`, `RG32F`, `R32_UINT`, `RGBA32_UINT` (C26–C29).
