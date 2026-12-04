@echo off
rem run.bat — запуск ОС в QEMU
cd /d "%~dp0"
if not exist os.img (
    echo os.img не найден, сначала: build.bat
    exit /b 1
)
qemu-system-x86_64 -drive format=raw,file=os.img
