# mkmeta.ps1 — сектор метаданных ядра для stage2 (LBA 32).
#
# Формат (см. boot/stage2/stage2.asm):
#   +0  dword размер kernel.bin в байтах
#   +4  dword сумма всех байт (mod 2^32)
#   +8  dword 'KRNL' (0x4C4E524B)
#   +12 dword число секторов
#   остальное — нули, всего 512 байт.
#
# Использование: powershell -File tools/mkmeta.ps1 build\kernel.bin build\ksize.bin
param(
    [Parameter(Mandatory=$true)][string]$In,
    [Parameter(Mandatory=$true)][string]$Out
)

$bytes = [System.IO.File]::ReadAllBytes($In)
[uint64]$sum = 0
foreach ($b in $bytes) { $sum = ($sum + $b) -band 0xFFFFFFFF }

$sectors = [uint32][math]::Ceiling($bytes.Length / 512.0)

$buf = New-Object byte[] 512
[Array]::Copy([BitConverter]::GetBytes([uint32]$bytes.Length), 0, $buf, 0, 4)
[Array]::Copy([BitConverter]::GetBytes([uint32]$sum),          0, $buf, 4, 4)
[Array]::Copy([BitConverter]::GetBytes([uint32]0x4C4E524B),    0, $buf, 8, 4)
[Array]::Copy([BitConverter]::GetBytes($sectors),              0, $buf, 12, 4)

[System.IO.File]::WriteAllBytes($Out, $buf)
