# sdl3_minimal

Prueba de humo mínima: comprueba que la cadena **SDL3 + wut + devkitPPC** enlaza y empaqueta un
`.wuhb`. Crea una ventana, imprime la versión de SDL y el driver de vídeo, y corre ~2 s de bucle
de eventos.

```bash
../../tools/wiiu-cmake.sh -B build -S .
../../tools/wiiu-cmake.sh --build build
ls -l build/sdl3_minimal.rpx build/sdl3_minimal.wuhb
```

Resultado esperado (verificado el 17 dic 2026, SDL 3.4.19): `sdl3_minimal.rpx` y
`sdl3_minimal.wuhb` de ~560 KB cada uno, enlazando `portlibs/wiiu/lib/libSDL3.a` de forma estática.

Es una prueba de **compilación y empaquetado**. Que arranque y se vea bien hay que comprobarlo en
consola real (Cemu no es fiel para GX2; ver `docs/COMPATIBILITY.md`, sección «Platform notes»).
