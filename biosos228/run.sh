#!/usr/bin/env bash
# run.sh — запуск ОС в QEMU
set -e
cd "$(dirname "$0")"
if [ ! -f os.img ]; then
    echo "os.img не найден, сначала: ./build.sh"
    exit 1
fi
exec qemu-system-x86_64 -drive format=raw,file=os.img
