@echo off
rem build.bat — сборка UltraZumerskayaOS (Windows)
rem Использование:
rem   build.bat           — авто-выбор тулчейна (llvm если есть, иначе gcc)
rem   build.bat llvm      — принудительно LLVM (clang + ld.lld)
rem   build.bat gcc       — принудительно GCC (MinGW-w64 i686)
rem   build.bat clean     — удалить build\ и os.img
setlocal enabledelayedexpansion
cd /d "%~dp0"

if /i "%~1"=="clean" (
    if exist build rmdir /s /q build
    if exist os.img del os.img
    if exist part.img del part.img
    del /q UZOS-v*.img 2>nul
    echo Cleaned.
    exit /b 0
)

rem ============================================================
rem Выбор тулчейна
rem ============================================================
set "TOOLCHAIN=%~1"
if "%TOOLCHAIN%"=="" set "TOOLCHAIN=auto"

if /i "%TOOLCHAIN%"=="auto" (
    where clang >nul 2>nul
    if not errorlevel 1 (
        ld.lld --version >nul 2>nul
        if not errorlevel 1 set "TOOLCHAIN=llvm"
    )
    if /i "%TOOLCHAIN%"=="auto" (
        where gcc >nul 2>nul
        if not errorlevel 1 set "TOOLCHAIN=gcc"
    )
    if /i "%TOOLCHAIN%"=="auto" (
        echo [ERROR] Не найден ни LLVM (clang+ld.lld), ни GCC
        echo   LLVM: https://releases.llvm.org
        echo   GCC:  MinGW-w64 i686 toolchain
        goto :fail
    )
)

if /i not "%TOOLCHAIN%"=="llvm" if /i not "%TOOLCHAIN%"=="gcc" (
    echo Неизвестный тулчейн '%TOOLCHAIN%'. Используй: llvm ^| gcc ^| auto
    goto :fail
)

echo === UltraZumerskayaOS build (%TOOLCHAIN%) ===
echo.

rem ============================================================
rem Auto-detect tool directories
rem ============================================================

rem --- LLVM ---
if /i "%TOOLCHAIN%"=="llvm" (
    set "LLVM_DIR="
    if exist "%ProgramFiles%\LLVM\bin\clang.exe"       set "LLVM_DIR=%ProgramFiles%\LLVM\bin"
    if not defined LLVM_DIR if exist "%ProgramFiles(x86)%\LLVM\bin\clang.exe" set "LLVM_DIR=%ProgramFiles(x86)%\LLVM\bin"
    if not defined LLVM_DIR if exist "%LOCALAPPDATA%\Programs\LLVM\bin\clang.exe" set "LLVM_DIR=%LOCALAPPDATA%\Programs\LLVM\bin"
    if not defined LLVM_DIR if exist "C:\LLVM\bin\clang.exe" set "LLVM_DIR=C:\LLVM\bin"
    if defined LLVM_DIR (
        set "PATH=!LLVM_DIR!;!PATH!"
        echo [info] LLVM: !LLVM_DIR!
    )
)

rem --- GCC (MinGW-w64) ---
if /i "%TOOLCHAIN%"=="gcc" (
    rem Ищем i686-w64-mingw32-gcc или обычный gcc с -m32
    where i686-w64-mingw32-gcc >nul 2>nul
    if not errorlevel 1 (
        set "GCC_PREFIX=i686-w64-mingw32-"
        echo [info] MinGW-w64 i686 found
    ) else (
        set "GCC_PREFIX="
        where gcc >nul 2>nul
        if not errorlevel 1 echo [info] gcc found (проверяем -m32...)
    )
)

rem --- NASM ---
set "NASM_DIR="
if exist "%ProgramFiles%\NASM\nasm.exe"       set "NASM_DIR=%ProgramFiles%\NASM"
if not defined NASM_DIR if exist "%ProgramFiles(x86)%\NASM\nasm.exe" set "NASM_DIR=%ProgramFiles(x86)%\NASM"
if not defined NASM_DIR if exist "C:\NASM\nasm.exe" set "NASM_DIR=C:\NASM"
if defined NASM_DIR (
    set "PATH=!NASM_DIR!;!PATH!"
    echo [info] NASM: !NASM_DIR!
)

rem --- dd (Git for Windows) ---
set "DD_DIR="
if exist "%ProgramFiles%\Git\usr\bin\dd.exe"       set "DD_DIR=%ProgramFiles%\Git\usr\bin"
if not defined DD_DIR if exist "%ProgramFiles(x86)%\Git\usr\bin\dd.exe" set "DD_DIR=%ProgramFiles(x86)%\Git\usr\bin"
if not defined DD_DIR if exist "%LOCALAPPDATA%\Programs\Git\usr\bin\dd.exe" set "DD_DIR=%LOCALAPPDATA%\Programs\Git\usr\bin"
if defined DD_DIR (
    set "PATH=!DD_DIR!;!PATH!"
    echo [info] dd: !DD_DIR!
)

rem --- mkfs.vfat (опционально) ---
set "MKFS_VFAT="
where mkfs.vfat >nul 2>nul
if not errorlevel 1 set "MKFS_VFAT=mkfs.vfat"
if not defined MKFS_VFAT (
    if exist "%ProgramFiles%\Git\usr\bin\mkfs.vfat.exe" set "MKFS_VFAT=%ProgramFiles%\Git\usr\bin\mkfs.vfat.exe"
)
if not defined MKFS_VFAT (
    if exist "%ProgramFiles%\mtools\mkfs.vfat.exe" set "MKFS_VFAT=%ProgramFiles%\mtools\mkfs.vfat.exe"
)
echo.

rem ============================================================
rem Проверка зависимостей
rem ============================================================
set "MISSING=0"

where nasm >nul 2>nul
if errorlevel 1 ( echo [ERROR] nasm not found & set "MISSING=1" )

if /i "%TOOLCHAIN%"=="llvm" (
    where clang >nul 2>nul
    if errorlevel 1 ( echo [ERROR] clang not found & set "MISSING=1" )
    ld.lld --version >nul 2>nul
    if errorlevel 1 ( echo [ERROR] ld.lld not found & set "MISSING=1" )
) else (
    if defined GCC_PREFIX (
        %GCC_PREFIX%gcc --version >nul 2>nul
        if errorlevel 1 ( echo [ERROR] %GCC_PREFIX%gcc not found & set "MISSING=1" )
    ) else (
        where gcc >nul 2>nul
        if errorlevel 1 ( echo [ERROR] gcc not found & set "MISSING=1" )
    )
    where ld >nul 2>nul
    if errorlevel 1 ( echo [ERROR] ld not found & set "MISSING=1" )
)

where dd >nul 2>nul
if errorlevel 1 ( echo [ERROR] dd not found & set "MISSING=1" )

if "%MISSING%"=="1" (
    echo.
    echo Установи недостающее:
    echo   nasm:  https://nasm.us
    echo   llvm:  https://releases.llvm.org  ^(или GCC: MinGW-w64 i686^)
    echo   dd:    Git for Windows ^(usr\bin\dd.exe^)
    goto :fail
)

rem --- проверка, что компилятор умеет i386 freestanding ---
if /i "%TOOLCHAIN%"=="llvm" (
    echo int main(void){return 0;}> "%TEMP%\uzos_cc_test.c"
    clang --target=i386-elf -ffreestanding -c "%TEMP%\uzos_cc_test.c" -o "%TEMP%\uzos_cc_test.o" >nul 2>nul
    if errorlevel 1 (
        echo [ERROR] clang не поддерживает --target=i386-elf
        del "%TEMP%\uzos_cc_test.*" >nul 2>nul
        goto :fail
    )
) else (
    echo int main(void){return 0;}> "%TEMP%\uzos_cc_test.c"
    if defined GCC_PREFIX (
        %GCC_PREFIX%gcc -ffreestanding -c "%TEMP%\uzos_cc_test.c" -o "%TEMP%\uzos_cc_test.o" >nul 2>nul
    ) else (
        gcc -m32 -ffreestanding -c "%TEMP%\uzos_cc_test.c" -o "%TEMP%\uzos_cc_test.o" >nul 2>nul
    )
    if errorlevel 1 (
        echo [ERROR] gcc не поддерживает нужную цель (нужен MinGW-w64 i686 или -m32)
        del "%TEMP%\uzos_cc_test.*" >nul 2>nul
        goto :fail
    )
)
del "%TEMP%\uzos_cc_test.*" >nul 2>nul

if not exist build mkdir build

rem --- конфигурация из boot.txt (ошибки игнорируются, берутся defaults) ---
where python >nul 2>nul
if not errorlevel 1 (
    python tools\mkconfig.py boot.txt build\boot_config.asm build\boot_config.h
) else (
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\mkconfig.ps1 boot.txt build\boot_config.asm build\boot_config.h
)
if errorlevel 1 goto :fail

rem ============================================================
rem 1. boot sector
rem ============================================================
echo [1/6] boot sector (MBR)
nasm -f bin -o build\boot.bin boot\boot.asm
if errorlevel 1 goto :fail

rem ============================================================
rem 2. stage2
rem ============================================================
echo [2/6] stage2
nasm -f bin -I boot\stage2\ -I graphics\ -I build\ -o build\stage2.bin boot\stage2\stage2.asm
if errorlevel 1 goto :fail

rem ============================================================
rem 3. kernel objects
rem ============================================================
echo [3/6] kernel objects (%TOOLCHAIN%)

if /i "%TOOLCHAIN%"=="llvm" (
    set "CFLAGS=--target=i386-elf -march=i386 -ffreestanding -nostdlib -fno-stack-protector -fno-pic -fno-pie -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -O2 -Wall -Wextra -I. -Ikernel -Ikernel/core -Ikernel/drivers -Ikernel/fs -Ikernel/ui -Ikernel/shell -Igraphics -Ibuild"
    set "CC=clang"
) else (
    set "CFLAGS=-march=i386 -ffreestanding -nostdlib -fno-stack-protector -fno-pic -fno-pie -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -O2 -Wall -Wextra -I. -Ikernel -Ikernel/core -Ikernel/drivers -Ikernel/fs -Ikernel/ui -Ikernel/shell -Igraphics -Ibuild"
    if defined GCC_PREFIX ( set "CC=%GCC_PREFIX%gcc" ) else ( set "CC=gcc" )
)

for %%S in (kernel\core\kernel.c kernel\core\cpu.c kernel\core\idt.c kernel\core\pit.c kernel\drivers\keyboard.c kernel\drivers\ata.c kernel\drivers\usb.c kernel\drivers\vga_text.c kernel\fs\fat32.c kernel\ui\menu.c kernel\ui\core_strip.c kernel\ui\settings.c kernel\ui\themes.c kernel\shell\shell.c graphics\framebuffer.c graphics\display.c graphics\ppm.c graphics\bmp.c graphics\avi.c graphics\font.c graphics\graphics.c) do (
    set "OBJ=build\%%~nS.o"
    echo       CC %%S
    !CC! !CFLAGS! -c -o "!OBJ!" "%%S"
    if errorlevel 1 goto :fail
)

rem ============================================================
rem 4. kernel asm
rem ============================================================
echo [4/6] kernel asm (nasm -f elf32)
nasm -f elf32 -o build\entry.o kernel\core\entry.asm
if errorlevel 1 goto :fail
nasm -f elf32 -o build\idt_asm.o kernel\core\idt_asm.asm
if errorlevel 1 goto :fail

rem ============================================================
rem 5. link kernel
rem ============================================================
echo [5/6] link kernel

set "OBJS=build\entry.o build\kernel.o build\cpu.o build\idt.o build\pit.o build\keyboard.o build\ata.o build\usb.o build\fat32.o build\menu.o build\core_strip.o build\settings.o build\shell.o build\themes.o build\vga_text.o build\idt_asm.o build\framebuffer.o build\display.o build\ppm.o build\bmp.o build\avi.o build\font.o build\graphics.o"

if /i "%TOOLCHAIN%"=="llvm" (
    ld.lld -m elf_i386 --oformat binary -T boot\linker_lld.ld -o build\kernel.bin %OBJS%
) else (
    ld -m elf_i386 -T boot\linker.ld -o build\kernel.bin %OBJS%
)
if errorlevel 1 goto :fail

rem ============================================================
rem 6. disk image
rem ============================================================
echo [6/6] os.img (MBR + stage2 + kernel + FAT32)

set "PART_START=2048"
set "PART_SIZE=131072"
set /a TOTAL_SECTORS=PART_START + PART_SIZE

rem --- метаданные ядра (сектор LBA 32): размер + сумма + магия ---
for %%F in (build\kernel.bin) do set /a KSEC=(%%~zF + 511) / 512
set "META_OK="
if exist tools\mkmeta.ps1 (
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\mkmeta.ps1 build\kernel.bin build\ksize.bin >nul 2>&1
    if not errorlevel 1 set "META_OK=1"
)
if not defined META_OK (
    echo [ERROR] Не удалось создать метаданные/контрольную сумму ядра.
    echo         Установи PowerShell и повтори сборку.
    goto :fail
)
echo       kernel: %KSEC% секторов, контрольная сумма записана

dd if=/dev/zero of=os.img bs=512 count=%TOTAL_SECTORS% status=none
if errorlevel 1 goto :fail
dd if=build\boot.bin   of=os.img bs=512 seek=0  conv=notrunc status=none
if errorlevel 1 goto :fail
dd if=build\stage2.bin of=os.img bs=512 seek=1  conv=notrunc status=none
if errorlevel 1 goto :fail
dd if=build\ksize.bin  of=os.img bs=512 seek=32 conv=notrunc status=none
if errorlevel 1 goto :fail
dd if=build\kernel.bin of=os.img bs=512 seek=33 conv=notrunc status=none
if errorlevel 1 goto :fail

if not defined MKFS_VFAT (
    echo.
    echo [WARN] mkfs.vfat не найден — FAT32 пропущен.
    echo        shell-команды (create/read/ls) работать не будут.
    echo        Установи mtools или собери образ в WSL.
    goto :image_done
)

dd if=/dev/zero of=part.img bs=512 count=%PART_SIZE% status=none
if errorlevel 1 goto :fail
"%MKFS_VFAT%" -F 32 -n UZOS part.img
if errorlevel 1 (
    echo [ERROR] mkfs.vfat failed
    goto :fail
)
dd if=part.img of=os.img bs=512 seek=%PART_START% conv=notrunc status=none
if errorlevel 1 goto :fail
del part.img
echo       FAT32 partition formatted (LBA %PART_START%)

:image_done
del /q UZOS-v*.img 2>nul
copy /Y os.img UZOS-v20261224b.img >nul
if errorlevel 1 goto :fail
for %%F in (os.img) do set "SIZE=%%~zF"
echo.
echo Готово: os.img (!SIZE! байт)
echo ДЛЯ ЗАПИСИ: UZOS-v20261224b.img (!SIZE! байт)
echo В образе есть метка: UZOS BUILD 20261224B
echo QEMU: qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0
echo.

rem Образ готов; удаляем промежуточные объектные файлы и бинарники.
rmdir /s /q build
echo Временная папка build удалена.
echo.

if /i "%~2"=="run" (
    qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0
)

echo.
pause
endlocal
exit /b 0

:fail
echo.
echo BUILD FAILED
pause
endlocal
exit /b 1
