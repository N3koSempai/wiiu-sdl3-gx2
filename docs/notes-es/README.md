# Working notes (in Spanish)

These are the project's working notes, kept as a record of what was decided, tried and measured. They are **in Spanish** and are not maintained
like the main documentation (see the [README](../../README.md) for that, in English). Some links inside them point to documents that were later
rewritten in English under `docs/`.

| Note | What it holds |
|---|---|
| `DECISIONES.md` | Decisions and why; GX2 findings (uniform blocks, byte order, MEM1…), numbered `D-n` / `V-n`. |
| `INCOGNITAS.md` | Open questions and what was confirmed (the `.wms` format, toolchain traps…). |
| `POST_MVP.md` | The roadmap: driver and shader-tool improvements, and the options for compute / storage buffers / indirect draw. |
| `FASE0_RESUMEN.md`, `FASE2_PLAN.md`, `FASE2_RONDA_EXTRA.md` | Summaries of the feasibility spike and of the SDL_gpu driver phase. |
| `STORAGE_COMPUTE_REFERENCIA.md` | Reference tables: what storage/compute features SDL_gpu has, what the Latte chip does natively, and how hard each is. Corrects the "GX2 has no compute" premise. |
| `GPU_SUITE.md` | How to read the results of the `gpu_suite` self-checking tests. |
| `PR_DBORTH.md` | What goes into the PRs to `dborth/SDL` (viewport fix, gpu render driver) and what stays out; current state of `external/SDL`. |
| `BUGS_DEL_DRIVER.md` | Real bugs of the GPU driver found with the public SDL_gpu examples (already fixed). |

The module's internals are in English: [docs/MODULE_INTERNALS.md](../MODULE_INTERNALS.md).
