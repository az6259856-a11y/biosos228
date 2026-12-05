@echo off
rem build.bat - UltraZumerskayaOS build (Windows)
rem Usage:  build.bat [gcc|llvm] [run|clean]
rem         set TOOLCHAIN=gcc & build.bat
rem Default: interactive menu if no argument given.
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "BUILD=build"

rem ============================================================
rem Toolchain selection: arg1 > TOOLCHAIN env > interactive menu
rem ============================================================
set "TC=%~1"
if /i "!TC!"=="clean" (
    if exist build rmdir /s /q build
    if exist os.img del /q os.img
    echo Cleaned: build, os.img
    goto :end_clean
)
if not defined TC set "TC=%TOOLCHAIN%"
if not defined TC (
    echo Choose toolchain:
    echo   [1] gcc  ^(MinGW^/-w64: gcc, ld, objcopy^)
    echo   [2] llvm ^(clang, ld.lld^)
    choice /c 12 /n /m "Enter 1 or 2: "
    if errorlevel 2 set "TC=llvm"
    if errorlevel 1 set "TC=gcc"
)
if /i not "!TC!"=="gcc" if /i not "!TC!"=="llvm" (
    echo ERROR: unknown toolchain "!TC!" ^(expected gcc or llvm^)
    goto :fail
)
if /i "!TC!"=="gcc" set "TC=gcc"
if /i "!TC!"=="llvm" set "TC=llvm"

echo === UltraZumerskayaOS build ^(!TC!^) ===
echo.

rem ============================================================
rem Auto-detect tool directories
rem ============================================================

rem --- LLVM (clang + ld.lld) ---
set "LLVM_DIR="
if exist "%ProgramFiles%\LLVM\bin\clang.exe"       set "LLVM_DIR=%ProgramFiles%\LLVM\bin"
if not defined LLVM_DIR if exist "%ProgramFiles(x86)%\LLVM\bin\clang.exe" set "LLVM_DIR=%ProgramFiles(x86)%\LLVM\bin"
if not defined LLVM_DIR if exist "%LOCALAPPDATA%\Programs\LLVM\bin\clang.exe" set "LLVM_DIR=%LOCALAPPDATA%\Programs\LLVM\bin"
if not defined LLVM_DIR if exist "C:\LLVM\bin\clang.exe" set "LLVM_DIR=C:\LLVM\bin"
if defined LLVM_DIR (
    set "PATH=!LLVM_DIR!;!PATH!"
    echo [info] LLVM found: !LLVM_DIR!
) else (
    echo [warn] LLVM not found in standard locations.
)

rem --- GCC (MinGW-w64 / MSYS2) ---
set "GCC_DIR="
if exist "C:\mingw64\bin\gcc.exe"               set "GCC_DIR=C:\mingw64\bin"
if not defined GCC_DIR if exist "C:\msys64\mingw64\bin\gcc.exe" set "GCC_DIR=C:\msys64\mingw64\bin"
if not defined GCC_DIR if exist "C:\msys64\ucrt64\bin\gcc.exe"  set "GCC_DIR=C:\msys64\ucrt64\bin"
if not defined GCC_DIR if exist "C:\TDM-GCC-64\bin\gcc.exe"     set "GCC_DIR=C:\TDM-GCC-64\bin"
if not defined GCC_DIR if exist "%ProgramFiles%\mingw64\bin\gcc.exe" set "GCC_DIR=%ProgramFiles%\mingw64\bin"
if defined GCC_DIR (
    where gcc >nul 2>nul || set "PATH=!GCC_DIR!;!PATH!"
    echo [info] GCC found: !GCC_DIR!
) else (
    echo [warn] GCC not found in standard locations.
)

rem --- NASM ---
set "NASM_DIR="
if exist "%ProgramFiles%\NASM\nasm.exe"       set "NASM_DIR=%ProgramFiles%\NASM"
if not defined NASM_DIR if exist "%ProgramFiles(x86)%\NASM\nasm.exe" set "NASM_DIR=%ProgramFiles(x86)%\NASM"
if not defined NASM_DIR if exist "C:\NASM\nasm.exe" set "NASM_DIR=C:\NASM"
if defined NASM_DIR (
    set "PATH=!NASM_DIR!;!PATH!"
    echo [info] NASM found: !NASM_DIR!
) else (
    echo [warn] NASM not found in standard locations.
)

rem --- dd (Git for Windows / UnxUtils) ---
set "DD_DIR="
if exist "%ProgramFiles%\Git\usr\bin\dd.exe"       set "DD_DIR=%ProgramFiles%\Git\usr\bin"
if not defined DD_DIR if exist "%ProgramFiles(x86)%\Git\usr\bin\dd.exe" set "DD_DIR=%ProgramFiles(x86)%\Git\usr\bin"
if not defined DD_DIR if exist "%LOCALAPPDATA%\Programs\Git\usr\bin\dd.exe" set "DD_DIR=%LOCALAPPDATA%\Programs\Git\usr\bin"
if defined DD_DIR (
    set "PATH=!DD_DIR!;!PATH!"
    echo [info] dd found: !DD_DIR!
) else (
    echo [warn] dd not found in standard locations.
)

rem --- mkfs.vfat (mtools, или WSL) ---
set "MKFS_VFAT="
where mkfs.vfat >nul 2>nul
if not errorlevel 1 set "MKFS_VFAT=mkfs.vfat"
if not defined MKFS_VFAT (
    if exist "%ProgramFiles%\Git\usr\bin\mkfs.vfat.exe" set "MKFS_VFAT=%ProgramFiles%\Git\usr\bin\mkfs.vfat.exe"
)
if not defined MKFS_VFAT (
    if exist "%ProgramFiles%\mtools\mkfs.vfat.exe" set "MKFS_VFAT=%ProgramFiles%\mtools\mkfs.vfat.exe"
)
if not defined MKFS_VFAT (
    echo [warn] mkfs.vfat not found. Install mtools or use WSL for image step.
)
echo.

rem ============================================================
rem Dependency check (по выбранному тулчейну)
rem ============================================================

set "MISSING=0"

where nasm >nul 2>nul
if errorlevel 1 ( echo [ERROR] nasm not found & set "MISSING=1" )

where dd >nul 2>nul
if errorlevel 1 ( echo [ERROR] dd not found & set "MISSING=1" )

if "!TC!"=="llvm" (
    where clang >nul 2>nul
    if errorlevel 1 ( echo [ERROR] clang not found & set "MISSING=1" )
    ld.lld --version >nul 2>nul
    if errorlevel 1 ( echo [ERROR] ld.lld not found & set "MISSING=1" )
)

if "!TC!"=="gcc" (
    where gcc >nul 2>nul
    if errorlevel 1 ( echo [ERROR] gcc not found & set "MISSING=1" )
    where ld >nul 2>nul
    if errorlevel 1 ( echo [ERROR] ld not found & set "MISSING=1" )
    where objcopy >nul 2>nul
    if errorlevel 1 ( echo [ERROR] objcopy not found & set "MISSING=1" )
)

if "%MISSING%"=="1" (
    echo.
    echo Install missing dependencies:
    echo   nasm:  https://nasm.us   ^(default: C:\Program Files\NASM^)
    echo   llvm:  https://releases.llvm.org   ^(default: C:\Program Files\LLVM^)
    echo   gcc:   https://www.mingw-w64.org / MSYS2 ^(winget install MartinStorsjo.LLVM-MinGW или winlibs^)
    echo   dd:    from Git for Windows   ^(usr\bin\dd.exe^)
    echo   mkfs.vfat: mtools, or build the image in WSL ^(see build.sh^)
    echo.
    goto :fail
)

rem --- sanity check компилятора ---
if "!TC!"=="llvm" (
    echo int main(void){return 0;}> "%TEMP%\uzos_cc_test.c"
    clang --target=i386-elf -ffreestanding -c "%TEMP%\uzos_cc_test.c" -o "%TEMP%\uzos_cc_test.o" >nul 2>nul
    if errorlevel 1 (
        echo [ERROR] clang does not support --target=i386-elf
        del "%TEMP%\uzos_cc_test.*" >nul 2>nul
        goto :fail
    )
    del "%TEMP%\uzos_cc_test.*" >nul 2>nul
)
if "!TC!"=="gcc" (
    echo int main(void){return 0;}> "%TEMP%\uzos_cc_test.c"
    gcc -m32 -ffreestanding -c "%TEMP%\uzos_cc_test.c" -o "%TEMP%\uzos_cc_test.o" >nul 2>nul
    if errorlevel 1 (
        echo [ERROR] gcc cannot build 32-bit objects ^(-m32 failed^).
        echo         On x64 MinGW install a multilib/i686 toolchain ^(winlibs i686, MSYS2 mingw32^).
        del "%TEMP%\uzos_cc_test.*" >nul 2>nul
        goto :fail
    )
    del "%TEMP%\uzos_cc_test.*" >nul 2>nul
)

if not exist build mkdir build

rem ============================================================
rem 1. boot sector (MBR)
rem ============================================================
echo [1/6] boot sector (MBR)
nasm -f bin -o build\boot.bin boot\boot.asm
if errorlevel 1 goto :fail

rem ============================================================
rem 2. stage2
rem ============================================================
echo [2/6] stage2
nasm -f bin -I boot\stage2\ -I graphics\ -o build\stage2.bin boot\stage2\stage2.asm
if errorlevel 1 goto :fail

rem ============================================================
rem 3. kernel objects (C)
rem ============================================================
set "CSOURCES=kernel\kernel.c kernel\idt.c kernel\pit.c kernel\keyboard.c kernel\ata.c kernel\fat32.c kernel\menu.c kernel\settings.c kernel\shell.c kernel\themes.c kernel\vga_text.c graphics\framebuffer.c graphics\display.c graphics\font.c graphics\graphics.c"

if "!TC!"=="llvm" (
    echo [3/6] kernel objects ^(clang^)
    set "CFLAGS=--target=i386-elf -march=i386 -ffreestanding -nostdlib -fno-stack-protector -fno-pic -fno-pie -mno-sse -mno-sse2 -mno-mmx -mno-80387 -fno-asynchronous-unwind-tables -O2 -Wall -Wextra -I."
    for %%S in (!CSOURCES!) do (
        set "OBJ=build\%%~nS.o"
        echo       CC %%S
        clang !CFLAGS! -c -o "!OBJ!" "%%S"
        if errorlevel 1 goto :fail
    )
)

if "!TC!"=="gcc" (
    echo [3/6] kernel objects ^(gcc^)
    set "CFLAGS=-m32 -ffreestanding -nostdlib -fno-pic -fno-pie -fno-stack-protector -march=i386 -mtune=i386 -mregparm=3 -fomit-frame-pointer -fno-asynchronous-unwind-tables -O2 -Wall -Wextra -I."
    for %%S in (!CSOURCES!) do (
        set "OBJ=build\%%~nS.o"
        echo       CC %%S
        gcc !CFLAGS! -c -o "!OBJ!" "%%S"
        if errorlevel 1 goto :fail
    )
)

rem ============================================================
rem 4. kernel asm objects (nasm elf32)
rem ============================================================
echo [4/6] kernel asm ^(nasm -f elf32^)
nasm -f elf32 -o build\idt_asm.o kernel\idt_asm.asm
if errorlevel 1 goto :fail

rem ============================================================
rem 5. link kernel
rem ============================================================
set "KOBJS=build\kernel.o build\idt.o build\pit.o build\keyboard.o build\ata.o build\fat32.o build\menu.o build\settings.o build\shell.o build\themes.o build\vga_text.o build\idt_asm.o build\framebuffer.o build\display.o build\font.o build\graphics.o"

if "!TC!"=="llvm" (
    echo [5/6] link kernel ^(ld.lld^)
    rem linker_lld.ld без OUTPUT_FORMAT(binary) — формат задаётся через --oformat
    ld.lld -m elf_i386 --oformat binary -T boot\linker_lld.ld -o build\kernel.bin !KOBJS!
    if errorlevel 1 goto :fail
)

if "!TC!"=="gcc" (
    echo [5/6] link kernel ^(GNU ld + objcopy^)
    ld -m elf_i386 -T boot\linker.ld -o build\kernel.elf !KOBJS!
    if errorlevel 1 goto :fail
    objcopy -O binary build\kernel.elf build\kernel.bin
    if errorlevel 1 goto :fail
    del build\kernel.elf
)

rem размер ядра: максимум 128 секторов = 65536 байт
for %%F in (build\kernel.bin) do set "KSIZE=%%~zF"
if !KSIZE! GTR 65536 (
    echo [ERROR] kernel.bin too big: !KSIZE! bytes ^(max 65536^)
    goto :fail
)

rem ============================================================
rem 6. disk image: MBR + gap + FAT32 partition (start LBA 2048)
rem ============================================================
echo [6/6] os.img ^(MBR + FAT32 partition^)

set "PART_START=2048"
set "PART_SIZE=131072"
set /a TOTAL_SECTORS=PART_START + PART_SIZE

rem 6a. Empty image
dd if=/dev/zero of=os.img bs=512 count=%TOTAL_SECTORS% status=none
if errorlevel 1 goto :fail

rem 6b. MBR
dd if=build\boot.bin of=os.img bs=512 seek=0 conv=notrunc status=none
if errorlevel 1 goto :fail

rem 6c. stage2 (LBA 1..)
dd if=build\stage2.bin of=os.img bs=512 seek=1 conv=notrunc status=none
if errorlevel 1 goto :fail

rem 6d. kernel (LBA 33..)
dd if=build\kernel.bin of=os.img bs=512 seek=33 conv=notrunc status=none
if errorlevel 1 goto :fail

rem 6e. FAT32 partition on LBA 2048
if not defined MKFS_VFAT (
    echo.
    echo [WARN] mkfs.vfat not found. Skipping FAT32 format.
    echo        The OS will boot but shell commands ^(create/read/ls^) won't work.
    echo        Install mtools or build the image in WSL ^(see build.sh^).
    goto :image_done
)

dd if=/dev/zero of=part.img bs=512 count=%PART_SIZE% status=none
if errorlevel 1 goto :fail

"%MKFS_VFAT%" -F 32 -n UZOS -s 1 part.img
if errorlevel 1 (
    echo [ERROR] mkfs.vfat failed.
    goto :fail
)

dd if=part.img of=os.img bs=512 seek=%PART_START% conv=notrunc status=none
if errorlevel 1 goto :fail
del part.img

:image_done

for %%F in (os.img) do set "SIZE=%%~zF"
echo.
echo Done: os.img ^(!SIZE! bytes, kernel !KSIZE! bytes, toolchain !TC!^)
echo.
echo QEMU:  qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0
echo USB:   Rufus -^> DD Image mode -^> os.img
echo.

if /i "%~2"=="run" (
    qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0
)

:end_clean
echo.
endlocal
exit /b 0

:end_ok
echo.
pause
endlocal
exit /b 0

:fail
echo.
echo BUILD FAILED. See error above.
pause
endlocal
exit /b 1
