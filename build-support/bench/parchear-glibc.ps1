# Parchea una copia de ld.so / libc.so.6 de glibc (aarch64) para que rseq, set_robust_list y get_robust_list
# devuelvan ENOSYS sin llamar al kernel: el filtro seccomp de las apps de Android mata el proceso (SIGSYS)
# si las llama. Busca «mov x8/w8, #nr» seguido (a <=16 instrucciones) de «svc #0» y cambia el svc por
# «movn x0, #37» (x0 = -38 = -ENOSYS).
# Uso: powershell -File parchear-glibc.ps1 <entrada> <salida>
param([string]$In, [string]$Out)
$b = [IO.File]::ReadAllBytes($In)
$nr = @{ 99 = 'set_robust_list'; 100 = 'get_robust_list'; 293 = 'rseq' }
$svc = 0xd4000001L; $enosys = 0x928004A0L
function W($o) { [int64][BitConverter]::ToUInt32($b, $o) }
$n = @{}
for ($o = 0; $o -le $b.Length - 4; $o += 4) {
    $w = W $o
    $isMov = $false
    # mov x8,#imm16 = 0xd2800008 | imm<<5 ; mov w8,#imm16 = 0x52800008 | imm<<5
    if (($w -band 0xff80001fL) -eq 0xd2800008L -or ($w -band 0xff80001fL) -eq 0x52800008L) { $isMov = $true; $imm = ($w -shr 5) -band 0xffff }
    if (-not $isMov -or -not $nr.ContainsKey([int]$imm)) { continue }
    for ($k = 1; $k -le 16; $k++) {
        if ($o + 4 * $k + 4 -gt $b.Length) { break }
        if ((W ($o + 4 * $k)) -eq $svc) {
            [BitConverter]::GetBytes([uint32]$enosys).CopyTo($b, $o + 4 * $k)
            $n[$nr[[int]$imm]] += 1
            break
        }
    }
}
[IO.File]::WriteAllBytes($Out, $b)
"parcheado: " + (($n.GetEnumerator() | ForEach-Object { "$($_.Key) x$($_.Value)" }) -join ', ')
