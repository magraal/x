#!/usr/bin/env bash
set -u

OUT="${1:-termux-probe.txt}"

{
  echo "== termux probe =="
  date -u +"utc=%Y-%m-%dT%H:%M:%SZ"
  echo "uname_m=$(uname -m)"
  echo "uname_a=$(uname -a)"
  echo "prefix=${PREFIX:-unset}"
  echo "home=${HOME:-unset}"
  echo "termux_version=${TERMUX_VERSION:-unset}"
  echo "android_api=$(getprop ro.build.version.sdk 2>/dev/null || echo unknown)"
  echo "android_release=$(getprop ro.build.version.release 2>/dev/null || echo unknown)"
  echo "abilist=$(getprop ro.product.cpu.abilist 2>/dev/null || echo unknown)"
  echo "abilist32=$(getprop ro.product.cpu.abilist32 2>/dev/null || echo unknown)"
  echo "abilist64=$(getprop ro.product.cpu.abilist64 2>/dev/null || echo unknown)"
  echo "soc=$(getprop ro.board.platform 2>/dev/null || echo unknown)"
  echo "egl_driver=$(getprop ro.hardware.egl 2>/dev/null || echo unknown)"
  echo "vulkan_driver=$(getprop ro.hardware.vulkan 2>/dev/null || echo unknown)"
  echo "page_size=$(getconf PAGESIZE 2>/dev/null || echo unknown)"
  echo "display=${DISPLAY:-unset}"

  echo "--- tools ---"
  for tool in proot box86 box64 wine wine64 termux-x11 vulkaninfo glxinfo adb; do
    if command -v "$tool" >/dev/null 2>&1; then
      echo "$tool=$(command -v "$tool")"
    else
      echo "$tool=missing"
    fi
  done

  echo "--- /dev nodes ---"
  for node in /dev/kgsl-3d0 /dev/mali0 /dev/dri/renderD128 /dev/dri/card0; do
    if [ -e "$node" ]; then
      echo "$node=present"
    else
      echo "$node=absent"
    fi
  done

  echo "--- version commands ---"
  if command -v proot >/dev/null 2>&1; then proot --version 2>&1 | head -n 1; fi
  if command -v box86 >/dev/null 2>&1; then box86 --version 2>&1 | head -n 3; fi
  if command -v box64 >/dev/null 2>&1; then box64 --version 2>&1 | head -n 3; fi
  if command -v wine >/dev/null 2>&1; then wine --version 2>&1 | head -n 1; fi

  echo "--- vulkan summary ---"
  if command -v vulkaninfo >/dev/null 2>&1; then
    vulkaninfo --summary 2>&1 | head -n 80
  else
    echo "skipped: vulkaninfo not installed"
  fi

  echo "--- glx info ---"
  if command -v glxinfo >/dev/null 2>&1; then
    glxinfo -B 2>&1 | head -n 50
  else
    echo "skipped: glxinfo not installed"
  fi

  echo "--- end ---"
} | tee "$OUT"
