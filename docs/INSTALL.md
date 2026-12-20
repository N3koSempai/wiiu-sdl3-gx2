# Installing the SDL3 module on your Wii U

> Built with supervised AI and manual testing on a real Wii U. See the [README](../README.md#sdl3-for-the-wii-u-on-top-of-gx2).

This page is for **people who want to run apps** that were made with this project. If you are a developer, read
[GETTING_STARTED.md](GETTING_STARTED.md) instead.

## Do I need this?

Only if an app tells you so. Apps come in two kinds:

- **Apps that use the module** are small and need `sdl3.wms` installed once (this page). If it is missing, they stop with a message
  that starts with *"This app needs the SDL3 module (sdl3.wms)…"*.
- **Apps with SDL built in** (static) are bigger and need nothing. Ignore this page for those.

## What you need

- A Wii U console that is already **running [Aroma](https://aroma.foryour.cafe/)** (the homebrew environment). If you can launch
  `.wuhb` apps from the Aroma menu, you are ready.
- An SD card (or USB drive) with the Aroma files on it, and a way to copy files to it from a computer.

The module has been tested on **one console** (a Wii U Retail, system version 5.5.6 USA), with **Aroma beta-26** and Environment Loader 0.3.2, and with the apps in this repository. It uses the
standard Aroma module system, so it should work wherever modules work, but "should" is not "tested".

## Install

1. Get **`sdl3.wms`**. (Until release packages exist, it is built from the source: see
   [GETTING_STARTED.md](GETTING_STARTED.md#2-get-the-sdk). The file is `src/module/sdl3.wms`.)
2. Copy it to this folder on the SD card, next to the other modules (such as `KernelModule.wms`):

   ```
   sd:/wiiu/environments/aroma/modules/sdl3.wms
   ```

3. Put the app (`something.wuhb`) in `sd:/wiiu/apps/`.
4. **Restart the console into Aroma.** Aroma only loads modules while it starts, so a module you just copied is not used until the
   next start. The same is true when you **update** the module: copy the new file over the old one and restart Aroma.
5. Open the app from the Aroma menu.

## Check that it works

Run an app that uses the module. If it opens normally, it works. If you see an error screen instead, find it below.

## Problems

| What you see | What it means | What to do |
|---|---|---|
| *"This app needs the SDL3 module (sdl3.wms), which is not loaded…"* | The module is not installed, or Aroma was not restarted after copying it. | Check the path above, then restart the console into Aroma. |
| *"The installed SDL3 module is not compatible with this app (different ABI version)."* | The app was built for a different version of the module. | Install the `sdl3.wms` that comes with the app (or the newest one) and restart Aroma. |
| *"…this app uses SDL_something, but the installed module does not provide it."* | The module is older than the app. | Update `sdl3.wms` and restart Aroma. |
| Black screen **before** the Aroma menu appears | Something is wrong with a module file. | Turn the console off, take the SD card to a computer, delete `sd:/wiiu/environments/aroma/modules/sdl3.wms`, and start again. Then tell the project which file you used. |
| The app starts, shows a black screen, and the console stops responding | A bug. | Restart the console. Please report it (see below). |

The module is only loaded by Aroma; it does not change the console's system in any way. **To remove it, delete the file** and
restart Aroma.

## Space and compatibility

- The module takes about **1.8 MB** of the memory Aroma reserves for all its modules (about 8.4 MB in total, shared). Having many
  modules installed at once could, in principle, run out of that space; nothing like that has been seen.
- It is **not** loaded by the Cemu emulator. Apps that need the module will not run in Cemu; use the static build of the app there.

## Reporting a problem

Say what you were doing, what you saw, which `sdl3.wms` version you installed (the file name or where it came from), and your
Aroma version. If the app can write a log, the apps in this repository write `sdl3_trace.txt` to the root of the SD card; attach it.
