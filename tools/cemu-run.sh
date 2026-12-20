#!/usr/bin/env bash
# Ejecuta un .wuhb en Cemu dentro de un Xvfb aislado y guarda capturas de pantalla.
#   tools/cemu-run.sh <app.wuhb> <segundos_hasta_captura> <salida_sin_ext> [n_capturas] [intervalo_s]
# Aislado: config/datos de Cemu en un directorio propio (no toca ~/.config/Cemu).
# Variables: CEMU_API=vulkan|opengl (def. vulkan), CEMU_ICD=lvp|radv (def. lvp = software, determinista)
set -euo pipefail
WUHB="$(readlink -f "$1")"; WAIT="${2:-8}"; OUT="$3"; N="${4:-1}"; STEP="${5:-3}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CEMU="$ROOT/emulador/Cemu-2.6-x86_64.AppImage"
WORK="${CEMU_WORK:-$ROOT/workspace/cemu}"; mkdir -p "$WORK/cfg/Cemu" "$WORK/data" "$(dirname "$OUT")"
DISP=":$((90 + RANDOM % 9))"
[ -f "$WORK/cfg/Cemu/settings.xml" ] || cp "$HOME/.config/Cemu/settings.xml" "$WORK/cfg/Cemu/settings.xml"
# Sin dispositivo de audio: en un entorno sin audio, Cemu se queda bloqueado al arrancar el título.
sed -i "s|<AsyncCompile>[a-z]*</AsyncCompile>|<AsyncCompile>${CEMU_ASYNC:-false}</AsyncCompile>|" "$WORK/cfg/Cemu/settings.xml"
sed -i "s|<TVDevice>[^<]*</TVDevice>|<TVDevice></TVDevice>|; s|<logflag>[0-9]*</logflag>|<logflag>${CEMU_LOGFLAG:-0}</logflag>|" "$WORK/cfg/Cemu/settings.xml"
# API gráfica de Cemu: 0 = OpenGL, 1 = Vulkan
case "${CEMU_API:-vulkan}" in opengl) A=0 ;; *) A=1 ;; esac
sed -i "/<Graphic>/,/<\/Graphic>/ s|<api>[0-9]*</api>|<api>$A</api>|" "$WORK/cfg/Cemu/settings.xml"
case "${CEMU_ICD:-lvp}" in
  lvp)  ICD=/usr/share/vulkan/icd.d/lvp_icd.json ;;
  radv) ICD=/usr/share/vulkan/icd.d/radeon_icd.json ;;
esac
Xvfb "$DISP" -screen 0 1280x744x24 -nolisten tcp >/dev/null 2>&1 &
XPID=$!
trap 'kill $CEMU_PID $XPID 2>/dev/null || true' EXIT
sleep 1
env DISPLAY="$DISP" GDK_BACKEND=x11 XDG_CONFIG_HOME="$WORK/cfg" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache" \
    VK_ICD_FILENAMES="$ICD" LIBGL_ALWAYS_SOFTWARE=1 APPIMAGE_EXTRACT_AND_RUN=1 \
    "$CEMU" -g "$WUHB" > "$OUT.cemu.log" 2>&1 &
CEMU_PID=$!
sleep "$WAIT"
for i in $(seq 1 "$N"); do
  ffmpeg -loglevel error -y -f x11grab -video_size 1280x744 -i "$DISP" -vf crop=1280:720:0:24 -frames:v 1 "$OUT.$i.png" || true
  [ "$i" -lt "$N" ] && sleep "$STEP"
done
cp "$WORK/data/Cemu/log.txt" "$OUT.log.txt" 2>/dev/null || true
echo "ok: $OUT.*.png"
