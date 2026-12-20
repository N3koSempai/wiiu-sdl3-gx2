# Benchmark base (H2) — GX2 directo, Wii U real (Aroma), 17 dic 2026

TV 1080p, vsync (16.54 ms/frame), 10 frames de calentamiento + 120 medidos. Fuente: `examples/h0_bench`.
BATCH = un solo draw con N quads; PERDRAW = un draw (con 2 `GX2Set*UniformBlock`) por quad.

| Config | CPU submit (µs/frame) | GPU hasta `GX2DrawDone` (µs/frame) |
|---|---|---|
| BATCH 1000 pequeños | 2 | 1046 |
| BATCH 10000 pequeños | 2 | 1395 |
| PERDRAW 1000 pequeños | 243 | 1913 |
| PERDRAW 10000 pequeños | 2419 | 8445 |
| BATCH 10000 grandes (64 px) | 2 | 11931 |
| PERDRAW 10000 grandes | 2419 | 12945 |

Coste por draw (2 SetUniformBlock + Draw): ~0.24 µs CPU y ~0.7 µs extra de GPU.
Umbral H2 provisional (D-18): con ~2000 draws/frame, driver ≤ ~15 % de CPU del frame (≈ ≤ 1 µs/draw) y GPU igual a GX2 directo; ajustable.
Cemu (llvmpipe) NO es representativo para estas cifras.

## Benchmark del driver SDL_gpu/GX2 (`examples/gpu_bench`, pendiente de medir en consola)
Mismas 6 configuraciones que arriba, a través de SDL_gpu. Columnas: REC (grabar, ≈ coste CPU del driver), SUBMIT, TOTAL (hasta WaitForGPUIdle) y FRAME. Comparar REC con "CPU submit" de GX2 directo y TOTAL con "GPU hasta GX2DrawDone".

### Driver SDL_gpu/GX2 en consola (18 dic 2026, TV 1080p, 120 frames)
Driver v1 (anillo 1 MiB, GX2Invalidate por push): PERDRAW 1000 = 1357 µs (1,36 µs/draw); 10000 = 24655 µs (paradas por anillo agotado) — NO cumple.
Anillo 8 MiB (sin paradas, coste lineal): V1 INV/PUSH 1,36 µs/draw; V2 invalidación por región + DCFlushRange 1,20 µs/draw (2000 draws = 2384 µs = 14,4 % del frame; umbral D-18 ≤ 15 %: justo). GX2 directo: 0,24 µs/draw. BATCH: 27 µs (sin sobrecoste). La suite completa pasa 100 % en hardware con V2.
Nota: la primera tanda usaba quads calculados con 1280x720 (2,25x más píxeles que h0_bench a 1920x1080): sus tiempos de GPU "LARGE" no eran comparables.

**V3 (invalidación por región + DCZeroRange) — adoptado como defecto.** PERDRAW 2000 = 1473 µs (0,74 µs/draw, 8,9 % del frame); 10000 pequeños 7267 µs; 10000 grandes 7264 µs, todos a 16,54 ms/frame (vsync). BATCH 28 µs. Suite completa 100 % en hardware con V3. **H2: CUMPLE** el umbral D-18 (≤15 % del frame con 2000 draws, ≈≤1 µs/draw, GPU igual a GX2 directo). Para Cemu: hint `SDL_GPU_GX2_UBO_INVALIDATE=perpush` (`-DGPU_SUITE_CEMU=ON`).
