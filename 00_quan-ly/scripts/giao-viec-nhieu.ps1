<#
.SYNOPSIS
  Giao nhiều phiếu việc cùng lúc (song song) bằng giao-viec.ps1. Công cụ nội bộ của Quân (hiện chưa dùng: runner = cursor).
.DESCRIPTION
  Mỗi phần tử của -Viec có dạng  <id>=<đường dẫn phiếu>  (ví dụ: hung=00_quan-ly/giao-viec/20261215-01-hung.md).
  Script chạy giao-viec.ps1 cho từng phiếu trong một tiến trình riêng, tối đa -ToiDa tiến trình cùng lúc,
  chờ tất cả xong rồi in bảng kết quả. Kết quả chi tiết của từng việc nằm ở <phiếu>.ketqua.md (do giao-viec.ps1 ghi).
  Chỉ giao song song những việc độc lập: KHÔNG giao hai việc cùng sửa một file, KHÔNG giao song song hai việc cùng chạy test trên một checkout (script này không đặt CCTEST_PORT_BASE và BUILD riêng cho từng việc; X4, QĐ-056).
  Từ 18/12/2026 (QĐ-030) mọi việc làm thẳng trên main, cùng một cây làm việc, không nhánh riêng, không worktree:
  các việc song song không được commit; Quân đọc diff rồi commit tuần tự.
  Mã thoát: 0 = mọi việc xong, 2 = có việc thiếu CLI, 1 = có việc lỗi.
  Tương thích Windows PowerShell 5.1. Lưu ý: khi chạy bằng  powershell -File, mảng phải viết cách nhau bằng dấu phẩy
  trong một tham số (script tự tách dấu phẩy và chấm phẩy).
.PARAMETER Viec
  Danh sách "id=phiếu". Ví dụ:  -Viec "hung=00_quan-ly/giao-viec/a.md","lan=00_quan-ly/giao-viec/b.md"
.PARAMETER ToiDa
  Số việc chạy cùng lúc (mặc định 3).
.PARAMETER Runner
  Ghi đè công cụ chạy cho mọi việc (claude | antigravity | cursor). Mặc định theo runner của từng người.
.PARAMETER DryRun
  Chỉ in lệnh của từng việc (truyền -DryRun cho giao-viec.ps1), không chạy CLI.
.PARAMETER TimeoutMinutes
  Thời gian tối đa mỗi việc (mặc định 30 phút).
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\giao-viec-nhieu.ps1 -Viec "hung=00_quan-ly/giao-viec/20261215-01-hung.md","lan=00_quan-ly/giao-viec/20261215-02-lan.md" -ToiDa 2 -DryRun
#>
[CmdletBinding()]
param(
  [Parameter(Mandatory = $true, Position = 0)][string[]]$Viec,
  [int]$ToiDa = 3,
  [string]$Runner = '',
  [string]$Root,
  [switch]$DryRun,
  [int]$TimeoutMinutes = 30
)
$ErrorActionPreference = 'Stop'

if (-not $Root) { $Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot) }
$Root = (Resolve-Path -LiteralPath $Root).Path
$one = Join-Path $PSScriptRoot 'giao-viec.ps1'
if (-not (Test-Path -LiteralPath $one)) { throw "Không thấy $one" }
if ($ToiDa -lt 1) { $ToiDa = 1 }
$hostExe = (Get-Process -Id $PID).Path

function Quote-Arg([string]$a) { return '"' + $a.Replace('"', '\"') + '"' }

# --- Phân tích danh sách việc --------------------------------------------------
$jobs = @()
$seen = @{}
foreach ($v in $Viec) {
  foreach ($piece in ($v -split '[,;]')) {
    $s = $piece.Trim().Trim('"').Trim("'").Trim()
    if (-not $s) { continue }
    $i = $s.IndexOf('=')
    if ($i -lt 1 -or $i -ge ($s.Length - 1)) { throw "Sai dạng '$s'. Cần: <id>=<đường dẫn phiếu>" }
    $id = $s.Substring(0, $i).Trim()
    $ph = $s.Substring($i + 1).Trim()
    $key = $ph.Replace('\', '/').ToLower()
    if ($seen.ContainsKey($key)) { throw "Phiếu bị khai báo hai lần: $ph" }
    $seen[$key] = $true
    $jobs += [pscustomobject]@{ Id = $id; Phieu = $ph; Proc = $null; Out = ''; Err = ''; Started = $null; Secs = 0; Exit = $null }
  }
}
if ($jobs.Count -eq 0) { throw 'Danh sách -Viec trống.' }

# --- Chạy song song, tối đa $ToiDa --------------------------------------------
$pending = New-Object System.Collections.ArrayList
foreach ($j in $jobs) { [void]$pending.Add($j) }
$running = New-Object System.Collections.ArrayList
Write-Host ('Giao ' + $jobs.Count + ' việc, tối đa ' + $ToiDa + ' việc cùng lúc.' + $(if ($DryRun) { ' [DRY]' } else { '' }))

function Start-Job1($j) {
  $j.Out = [IO.Path]::GetTempFileName()
  $j.Err = [IO.Path]::GetTempFileName()
  $argStr = '-NoProfile -ExecutionPolicy Bypass -File ' + (Quote-Arg $one) + ' -Id ' + $j.Id + ' -Phieu ' + (Quote-Arg $j.Phieu) + ' -Root ' + (Quote-Arg $Root) + ' -TimeoutMinutes ' + $TimeoutMinutes
  if ($Runner) { $argStr += ' -Runner ' + $Runner }
  if ($DryRun) { $argStr += ' -DryRun' }
  $j.Started = Get-Date
  $j.Proc = Start-Process -FilePath $hostExe -ArgumentList $argStr -RedirectStandardOutput $j.Out -RedirectStandardError $j.Err -NoNewWindow -PassThru
  $null = $j.Proc.Handle   # giữ handle để đọc được ExitCode sau khi tiến trình kết thúc
  Write-Host ('  bắt đầu: ' + $j.Id + ' <- ' + $j.Phieu)
}

while ($pending.Count -gt 0 -or $running.Count -gt 0) {
  foreach ($j in @($running)) {
    if ($j.Proc.HasExited) {
      $j.Proc.WaitForExit()
      $j.Exit = $j.Proc.ExitCode
      $j.Secs = [math]::Round(((Get-Date) - $j.Started).TotalSeconds, 0)
      [void]$running.Remove($j)
      Write-Host ('  xong    : ' + $j.Id + ' (mã thoát ' + $j.Exit + ', ' + $j.Secs + ' giây)')
    }
  }
  while ($pending.Count -gt 0 -and $running.Count -lt $ToiDa) {
    $next = $pending[0]; $pending.RemoveAt(0)
    Start-Job1 $next
    [void]$running.Add($next)
    Start-Sleep -Milliseconds 800
  }
  if ($running.Count -gt 0) { Start-Sleep -Seconds 2 }
}

# --- Báo cáo -----------------------------------------------------------------
Write-Host ''
$anyFail = $false; $anyCli = $false
foreach ($j in $jobs) {
  $ph = $j.Phieu.Replace('\', '/')
  $kq = [IO.Path]::ChangeExtension($ph, $null).TrimEnd('.') + '.ketqua.md'
  $tt = 'lỗi'
  if ($j.Exit -eq 0) { $tt = 'xong' }
  elseif ($j.Exit -eq 2) { $tt = 'thiếu CLI'; $anyCli = $true }
  if ($j.Exit -ne 0) { $anyFail = $true }
  if ($DryRun) { $tt = 'dry-run' }
  Write-Host ($tt.PadRight(10) + ' ' + $j.Id.PadRight(8) + ' ' + $kq)
  if ($j.Exit -ne 0 -and (Test-Path -LiteralPath $j.Err)) {
    $e = (Get-Content -LiteralPath $j.Err -ErrorAction SilentlyContinue | Select-Object -First 3) -join ' | '
    if ($e) { Write-Host ('           stderr: ' + $e) }
  }
  Remove-Item -LiteralPath $j.Out, $j.Err -Force -ErrorAction SilentlyContinue
}
if ($anyCli) { exit 2 }
if ($anyFail) { exit 1 }
exit 0
