<#
.SYNOPSIS
  Chạy MỘT phiếu giao việc (đã được Lang duyệt) bằng Claude Code hoặc Antigravity CLI, không tương tác, từ cmd/PowerShell.
.DESCRIPTION
  Các bước:
    1. Đọc phiếu; TỪ CHỐI nếu phiếu chưa được Lang duyệt (Trạng thái = "đã duyệt" và "Duyệt bởi" có "Lang"),
       phụ thuộc chưa xong, phiếu code thiếu phiếu review/kiểm thử kèm mà mức của nó đòi (dòng "Mức", QĐ-053:
       M0 không đòi, M1 chỉ review, M2-M4 cả hai; thiếu "Mức" thì coi là M3), phiếu chạm kiến trúc hệ thống mà không phải
       phiếu đề xuất kiến trúc (de-xuat-kt), hoặc đang có phiếu khác chạy test (không chạy test song song).
    2. Chuẩn bị: mọi phiếu chạy thẳng trên main (Lang 18/12/2026, QĐ-030; QUY-TRINH-PO.md §3.7): không tạo nhánh,
       không dùng git worktree, các phiếu chạy tuần tự trong thư mục dự án. Không bao giờ push, không merge.
    3. Dựng lời nhắc (chỉ ASCII, trỏ tới prompt thành viên + phiếu) rồi chạy CLI không tương tác:
         claude : claude -p "<lời nhắc>" --agent <id> --output-format json --permission-mode ... --allowedTools ... --disallowedTools ...
         agy    : agy -p "<lời nhắc>" --agent <id> --output-format json --print-timeout <n>m --mode <accept-edits|auto|...>
    4. Ghi log vào 00_quan-ly/giao-viec/log/, kết quả vào <phiếu>.ketqua.md, kiểm tra file đã sửa có nằm trong danh sách
       "Được sửa" không (vi phạm => trạng thái "bị chặn"), thêm một dòng vào TRANG-THAI.md, đổi trạng thái phiếu.
       Không ghi 00_quan-ly/nhat-ky.md nữa (Lang 24/12/2026, QĐ-051: git log là nhật ký).
  Tương thích Windows PowerShell 5.1. Đầu ra UTF-8 không BOM.
  Mã thoát: 0 xong · 1 CLI lỗi · 2 thiếu CLI · 3 bị từ chối (chưa duyệt / điều kiện chưa đủ) · 4 trạng thái git hoặc khóa test không cho chạy · 5 vi phạm phạm vi sau khi chạy.
  CẢNH BÁO: nếu biến môi trường ANTHROPIC_API_KEY được đặt, Claude Code sẽ dùng khóa đó thay vì tài khoản đã đăng nhập.
  Mặc định script GỠ biến này khỏi tiến trình con (không đổi máy); dùng -GiuApiKey để giữ.
  Cú pháp agy: các cờ -p, --agent, --output-format, --print-timeout, --mode, --model có trong tài liệu Antigravity CLI,
  nhưng CHƯA được chạy thử trên máy này; chế độ accept-edits vẫn hỏi trước khi chạy lệnh terminal (xem HUONG-DAN.md).
Trợ giúp thêm:
  -Cho            Nếu thư mục làm việc đang bị một phiếu khác giữ khóa: chờ (tối đa 240 phút) thay vì từ chối.
  -DanhDauLai     Đánh dấu lại trạng thái một phiếu đã chạy mà không chạy lại (ví dụ phiếu bị chặn nhầm):
                  cần có <phiếu>.ketqua.md, -TrangThai và -LyDo. Ghi dòng vào ketqua, TRANG-THAI.md.
                  Không chạy CLI, không đổi nhánh, không sửa mã.
.PARAMETER Phieu
  Đường dẫn file phiếu (trong thư mục dự án, tên không dấu, không khoảng trắng).
.PARAMETER Runner
  claude | antigravity (agy). Mặc định lấy từ dòng "Runner / model gợi ý" của phiếu.
.PARAMETER Model
  Ghi đè model (claude: opus|sonnet|haiku hoặc ID đầy đủ; agy: tên model của agy). Mặc định: gợi ý trong phiếu / model của agent.
.PARAMETER Worktree
  KHÔNG CÒN DÙNG (QĐ-030: làm thẳng trên main; main không checkout được ở hai thư mục). Truyền vào thì bị từ chối.
.PARAMETER DryRun
  Chỉ in kế hoạch và các vấn đề (nếu có); không ghi file, không chạy CLI. Phiếu chưa duyệt vẫn được in kế hoạch.
.PARAMETER MaxTurns
  Giới hạn số lượt của claude (--max-turns). Mặc định 0 = không truyền cờ này, vì cờ không xuất hiện trong 'claude --help' bản 2.1.347 (chưa kiểm chứng); giới hạn bằng -TimeoutMinutes và -MaxBudgetUsd.
.PARAMETER TuCommit
  Sau khi chạy, nếu không vi phạm phạm vi và còn thay đổi chưa commit, script tự git add (chỉ file được phép) và git commit
  với "Thông điệp commit" của phiếu + dòng "Agent: <id>". Hữu ích khi agy ở chế độ accept-edits không chạy được git.
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\chay-phieu.ps1 -Phieu 00_quan-ly\giao-viec\20261215-x1\01-long-code.md -Runner claude -DryRun
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\chay-phieu.ps1 -DanhDauLai -Phieu 00_quan-ly\giao-viec\<dot>\02-dung-duyet-lld.md -TrangThai "đã trả kết quả" -LyDo "bị chặn nhầm do phiếu khác chạy song song"
#>
[CmdletBinding()]
param(
  [Parameter(Mandatory = $true, Position = 0)][string]$Phieu,
  [ValidateSet('claude', 'antigravity', 'agy')][string]$Runner,
  [string]$Model = '',
  [switch]$Worktree,
  [switch]$DryRun,
  [switch]$TuCommit,
  [switch]$GiuApiKey,
  [switch]$Cho,
  [switch]$DanhDauLai,
  [string]$TrangThai = '',
  [string]$LyDo = '',
  [string]$Root,
  [int]$TimeoutMinutes = 45,
  [int]$MaxTurns = 0,
  [double]$MaxBudgetUsd = 0,
  [string]$AgyMode = 'accept-edits'
)
$ErrorActionPreference = 'Stop'
try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch { }

if (-not $Root) { $Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot) }
$Root = (Resolve-Path -LiteralPath $Root).Path
$Utf8NoBom = New-Object System.Text.UTF8Encoding($false)
$LF = [string][char]10
$CR = [string][char]13
$BT = [string][char]96
$inv = [Globalization.CultureInfo]::InvariantCulture

function Get-Prop($obj, [string]$name, $default = $null) {
  if ($null -eq $obj) { return $default }
  $p = $obj.PSObject.Properties[$name]
  if ($null -eq $p -or $null -eq $p.Value) { return $default }
  return $p.Value
}
function Read-Utf8([string]$path) { return ([IO.File]::ReadAllText($path, $Utf8NoBom)).Replace($CR + $LF, $LF).Replace($CR, $LF) }
function Fail([string]$msg, [int]$code = 1) { Write-Host ''; Write-Host $msg -ForegroundColor Red; exit $code }
$script:problems = New-Object System.Collections.ArrayList
function Policy([string]$msg, [int]$code = 3) {
  if ($DryRun) { [void]$script:problems.Add($msg); Write-Host ('  [!] ' + $msg) -ForegroundColor Yellow }
  else { Fail ('TỪ CHỐI: ' + $msg) $code }
}
function Quote-Arg([string]$a) {
  if ($a.Length -eq 0) { return '""' }
  if ($a -match '[\s"()*&|<>^%]') { return '"' + $a.Replace('"', '\"') + '"' }
  return $a
}
function Get-FieldRaw([string]$raw, [string]$label) {
  $mm = [regex]::Match($raw, '(?m)^\|\s*' + [regex]::Escape($label) + '\s*\|\s*(.*?)\s*\|\s*$')
  if ($mm.Success) { return $mm.Groups[1].Value.Trim() }
  return ''
}
function Get-Section([string]$raw, [string]$title) {
  $mm = [regex]::Match($raw, '(?ms)^##\s+' + [regex]::Escape($title) + '[^\n]*\n(.*?)(?=^##\s|\z)')
  if ($mm.Success) { return $mm.Groups[1].Value }
  return ''
}
function Get-Items([string]$sectionText) {
  $res = @()
  foreach ($line in ($sectionText -split $LF)) {
    if ($line -match '^\s*[-*]\s') {
      foreach ($m2 in [regex]::Matches($line, '[' + $BT + ']([^' + $BT + ']+)[' + $BT + ']')) { $res += $m2.Groups[1].Value.Trim() }
    }
  }
  return $res
}
function Test-Match([string]$path, [string[]]$patterns) {
  $p = $path.Replace('\', '/').TrimStart('/')
  foreach ($pt in $patterns) {
    $q = ([string]$pt).Trim().Replace('\', '/')
    if ($q.StartsWith('./')) { $q = $q.Substring(2) }
    if (-not $q) { continue }
    if ($q.Contains('*')) { if ($p -like $q) { return $true } }
    elseif ($q.EndsWith('/')) { if ($p.StartsWith($q, [StringComparison]::OrdinalIgnoreCase)) { return $true } }
    else { if (($p -ieq $q) -or $p.StartsWith($q + '/', [StringComparison]::OrdinalIgnoreCase)) { return $true } }
  }
  return $false
}
function Git-In([string]$dir, [string[]]$GitArgs) {
  $old = $ErrorActionPreference
  $ErrorActionPreference = 'Continue'
  try {
    $out = & git -C $dir -c core.quotepath=off @GitArgs 2>&1 | ForEach-Object { $_.ToString() }
    $code = $LASTEXITCODE
  } finally { $ErrorActionPreference = $old }
  # Out-String nối dòng bằng CRLF trên Windows; chuẩn hóa về LF vì mọi nơi gọi đều tách bằng $LF (không thì đường dẫn dính "\r" và không khớp "Được sửa").
  return [pscustomobject]@{ Code = $code; Out = (($out | Out-String).Replace($CR + $LF, $LF).Replace($CR, $LF).TrimEnd()) }
}
function To-Wsl([string]$winPath) {
  $p = $winPath.Replace('\', '/')
  if ($p -match '^([A-Za-z]):/(.*)$') { return '/mnt/' + $Matches[1].ToLower() + '/' + $Matches[2] }
  return $p
}
function Get-DirSig([string[]]$paths) {
  $sig = @()
  foreach ($d in $paths) {
    if (-not (Test-Path -LiteralPath $d)) { $sig += ($d + ':none'); continue }
    $it = Get-Item -LiteralPath $d -Force
    if ($it.PSIsContainer) { $files = @(Get-ChildItem -LiteralPath $d -Recurse -File -Force -ErrorAction SilentlyContinue | Where-Object { $_.FullName -notmatch '\\giao-viec\\log\\' }) } else { $files = @($it) }
    $len = 0; $ticks = 0
    foreach ($f in $files) { $len += $f.Length; if ($f.LastWriteTimeUtc.Ticks -gt $ticks) { $ticks = $f.LastWriteTimeUtc.Ticks } }
    $sig += ($d + ':' + $files.Count + ':' + $len + ':' + $ticks)
  }
  return ($sig -join '|')
}

# --- Khóa theo thư mục làm việc và khóa ghi file quản lý ---------------------
function Get-LockOwner([string]$path) {
  try { return (Read-Utf8 $path).Trim() } catch { return '' }
}
function Test-LockAlive([string]$owner) {
  if ($owner -notmatch '^(\d+)\|') { return $false }
  return [bool](Get-Process -Id ([int]$Matches[1]) -ErrorAction SilentlyContinue)
}
function New-LockFile([string]$path, [string]$content) {
  try {
    $fs = [IO.File]::Open($path, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try { $by = $Utf8NoBom.GetBytes($content); $fs.Write($by, 0, $by.Length) } finally { $fs.Close() }
    return $true
  } catch [System.IO.IOException] { return $false }
}
# Trả về $true nếu lấy được khóa; $false nếu đang có tiến trình khác giữ (và -Cho không bật / hết giờ chờ).
function Enter-DirLock([string]$path, [string]$label, [bool]$wait, [int]$maxWaitMinutes) {
  $deadline = (Get-Date).AddMinutes($maxWaitMinutes)
  $told = $false
  while ($true) {
    $content = [string]$PID + '|' + $ma + '|' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss') + '|' + $label
    if (New-LockFile $path $content) { return $true }
    $owner = Get-LockOwner $path
    if (-not (Test-LockAlive $owner)) {
      $age = 999
      try { $age = ((Get-Date) - (Get-Item -LiteralPath $path -Force).LastWriteTime).TotalSeconds } catch { }
      if ($owner -match '^\d+\|' -or $age -gt 30) { Remove-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue; continue }
      Start-Sleep -Milliseconds 300; continue
    }
    if (-not $wait -or (Get-Date) -gt $deadline) { $script:lockOwner = $owner; return $false }
    if (-not $told) { Write-Host ('Đang chờ khóa của thư mục làm việc (' + $label + '), đang giữ bởi: ' + $owner) -ForegroundColor Yellow; $told = $true }
    Start-Sleep -Seconds 5
  }
}
function Exit-DirLock([string]$path) {
  if (-not $path) { return }
  $owner = Get-LockOwner $path
  if ($owner -match ('^' + [string]$PID + '\|')) { Remove-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue }
}
# Khóa ghi ngắn hạn cho TRANG-THAI.md / phiếu / ketqua (dùng chung giữa repo chính và các worktree).
$script:wlDepth = 0
function Enter-WriteLock {
  if ($script:wlDepth -gt 0) { $script:wlDepth++; return $true }   # cùng tiến trình: khóa lồng nhau
  $path = Join-Path $logDir '.write-lock'
  $deadline = (Get-Date).AddSeconds(120)
  while ($true) {
    if (New-LockFile $path ([string]$PID + '|' + $ma)) { $script:wlDepth = 1; return $true }
    $owner = Get-LockOwner $path
    $age = 999
    try { $age = ((Get-Date) - (Get-Item -LiteralPath $path -Force).LastWriteTime).TotalSeconds } catch { }
    if ((-not (Test-LockAlive $owner) -and ($owner -match '^\d+\|' -or $age -gt 30)) -or $age -gt 120) { Remove-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue; continue }
    if ((Get-Date) -gt $deadline) { return $false }
    Start-Sleep -Milliseconds 200
  }
}
function Exit-WriteLock {
  if ($script:wlDepth -gt 1) { $script:wlDepth--; return }
  $script:wlDepth = 0
  $path = Join-Path $logDir '.write-lock'
  $owner = Get-LockOwner $path
  if ($owner -match ('^' + [string]$PID + '\|')) { Remove-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue }
}
function Get-LockDir { New-Item -ItemType Directory -Force -Path $logDir | Out-Null }
function Get-FileHashSafe([string]$path) {
  if (-not (Test-Path -LiteralPath $path)) { return 'none' }
  try { return (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash } catch { return 'unreadable' }
}
function Get-LockName([string]$dir) {
  $n = $dir.Replace('\', '/').TrimEnd('/').ToLowerInvariant()
  $sha = [Security.Cryptography.SHA256]::Create()
  $h = ($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($n)) | ForEach-Object { $_.ToString('x2') }) -join ''
  return '.dir-' + $h.Substring(0, 16) + '.lock'
}

$logDir = Join-Path $Root '00_quan-ly/giao-viec/log'

# --- 1. Đọc phiếu ------------------------------------------------------------
$phieuFull = $Phieu
if (-not [IO.Path]::IsPathRooted($phieuFull)) {
  if (Test-Path -LiteralPath $phieuFull) { $phieuFull = (Resolve-Path -LiteralPath $phieuFull).Path } else { $phieuFull = Join-Path $Root $Phieu }
}
if (-not (Test-Path -LiteralPath $phieuFull)) { Fail "Không thấy phiếu: $Phieu" }
$phieuFull = (Resolve-Path -LiteralPath $phieuFull).Path
$rootPrefix = $Root.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
if (-not $phieuFull.StartsWith($rootPrefix, [StringComparison]::OrdinalIgnoreCase)) { Fail "Phiếu phải nằm trong thư mục dự án ($Root)." }
$phieuRel = $phieuFull.Substring($rootPrefix.Length).Replace('\', '/')
if ($phieuRel -notmatch '^[A-Za-z0-9_./-]+$') { Fail "Đường dẫn phiếu '$phieuRel' có ký tự có dấu/đặc biệt. Đặt tên phiếu bằng chữ không dấu, không khoảng trắng." }
if ($phieuRel -notlike '00_quan-ly/giao-viec/*') { Fail "Phiếu phải nằm dưới 00_quan-ly/giao-viec/ (hiện: $phieuRel)." }
$raw = Read-Utf8 $phieuFull
$ticketDir = Split-Path -Parent $phieuFull

$ma = Get-FieldRaw $raw 'Mã'
$kind = (Get-FieldRaw $raw 'Loại phiếu').ToLowerInvariant()
$nguoi = Get-FieldRaw $raw 'Người nhận'
$status = (Get-FieldRaw $raw 'Trạng thái').ToLowerInvariant()
$duyet = Get-FieldRaw $raw 'Duyệt bởi'
$rm = Get-FieldRaw $raw 'Runner / model gợi ý'
$branch = Get-FieldRaw $raw 'Nhánh'
$base = Get-FieldRaw $raw 'Tách từ'
$wtField = (Get-FieldRaw $raw 'Worktree').ToLowerInvariant()
$testField = (Get-FieldRaw $raw 'Chạy test (WSL)').ToLowerInvariant()
$archField = (Get-FieldRaw $raw 'Chạm kiến trúc hệ thống').ToLowerInvariant()
$gateField = Get-FieldRaw $raw 'Cổng PO chạm'
$depField = Get-FieldRaw $raw 'Phụ thuộc phiếu'
$revField = Get-FieldRaw $raw 'Phiếu review kèm'
$tstField = Get-FieldRaw $raw 'Phiếu test kèm'
$commitMsg = Get-FieldRaw $raw 'Thông điệp commit'
# Mức phức tạp của phiếu (QĐ-053, QUY-TRINH-PO.md §3.8): chấp nhận dạng 'M2 — lý do'; thiếu hoặc không đọc được => M3 (chặt nhất).
$mucRaw = Get-FieldRaw $raw 'Mức'
$muc = 'M3'; $mucStated = $false
if ($mucRaw -match '^\s*[Mm]([0-4])(?![0-9])') { $muc = 'M' + $Matches[1]; $mucStated = $true }
if (-not $base) { $base = 'main' }
if (-not $ma -or $ma -match '[<>]') { Fail "Phiếu chưa có Mã hợp lệ (dòng '| Mã | ... |')." }
$safeId = ($ma -replace '[^A-Za-z0-9._-]', '_')
$kinds = @('code', 'kiem-thu', 'review', 'de-xuat-kt', 'tai-lieu')
if ($kinds -notcontains $kind) { Fail "Loại phiếu '$kind' không hợp lệ. Dùng: $($kinds -join ', ')." }

# --- Chế độ đánh dấu lại (không chạy CLI) -------------------------------------
if ($DanhDauLai) {
  $valid = @('đã trả kết quả', 'xong', 'đã duyệt', 'lỗi', 'bị chặn', 'hủy')
  $TrangThai = $TrangThai.Trim().ToLowerInvariant()
  if ($valid -notcontains $TrangThai) { Fail ("-TrangThai phải là một trong: " + ($valid -join ', ')) 3 }
  if (-not $LyDo.Trim()) { Fail '-DanhDauLai cần -LyDo "..." để ghi vào ketqua và TRANG-THAI.md.' 3 }
  $kq = [IO.Path]::ChangeExtension($phieuFull, $null).TrimEnd('.') + '.ketqua.md'
  if (-not (Test-Path -LiteralPath $kq)) { Fail ('Không thấy ' + $kq + ': phiếu chưa từng chạy nên không đánh dấu lại được.') 3 }
  $oldSt = (Get-FieldRaw (Read-Utf8 $phieuFull) 'Trạng thái')
  $kqRel = $kq.Substring($rootPrefix.Length).Replace('\', '/')
  Write-Host ('Phiếu     : ' + $ma + '  ' + $phieuRel)
  Write-Host ('Đánh dấu lại: "' + $oldSt + '" -> "' + $TrangThai + '"   lý do: ' + $LyDo)
  if ($DryRun) { Write-Host '[DRY] Không ghi gì.'; exit 0 }
  Get-LockDir
  if (-not (Enter-WriteLock)) { Fail 'Không lấy được khóa ghi file quản lý (có lần chạy khác đang ghi). Thử lại sau.' 4 }
  try {
    $r2 = Read-Utf8 $phieuFull
    $rx = New-Object System.Text.RegularExpressions.Regex('(?m)^(\|\s*Trạng thái\s*\|\s*)(.*?)(\s*\|\s*)$')
    $m2 = $rx.Match($r2)
    if (-not $m2.Success) { Fail 'Phiếu không có dòng "| Trạng thái | ... |".' 3 }
    $g2 = $m2.Groups[2]
    [IO.File]::WriteAllText($phieuFull, ($r2.Substring(0, $g2.Index) + $TrangThai + $r2.Substring($g2.Index + $g2.Length)), $Utf8NoBom)
    $now = Get-Date
    $note = '## Đánh dấu lại thủ công ' + $now.ToString('yyyy-MM-dd HH:mm:ss', $inv) + ' (PO)' + $LF + $LF + '- Trạng thái: "' + $oldSt + '" -> "' + $TrangThai + '"' + $LF + '- Lý do: ' + $LyDo + $LF + '- Không chạy lại CLI; kết quả lần chạy trước giữ nguyên ở trên/dưới.' + $LF + $LF
    [IO.File]::AppendAllText($kq, $note, $Utf8NoBom)
    $tt = Join-Path $Root '00_quan-ly/TRANG-THAI.md'
    if (Test-Path -LiteralPath $tt) {
      $t = Read-Utf8 $tt
      $hdr = '## Nhật ký chạy phiếu (tự động, chay-phieu.ps1)'
      if ($t -notmatch [regex]::Escape($hdr)) { $t = $t.TrimEnd() + $LF + $LF + $hdr + $LF + '(Mỗi dòng do script ghi sau mỗi lần chạy một phiếu; Quân đọc rồi cập nhật bảng "Đang chạy".)' + $LF }
      $t = $t.TrimEnd() + $LF + '- ' + $now.ToString('yyyy-MM-dd HH:mm', $inv) + ' — ' + $ma + ' — đánh dấu lại thủ công (PO) — "' + $oldSt + '" -> "' + $TrangThai + '" — lý do: ' + $LyDo + ' — ' + $BT + $kqRel + $BT + $LF
      [IO.File]::WriteAllText($tt, $t, $Utf8NoBom)
    }
  } finally { Exit-WriteLock }
  Write-Host 'Đã đánh dấu lại. Đã ghi vào phiếu, ketqua và TRANG-THAI.md.'
  exit 0
}

# thành viên
$teamPath = Join-Path $Root '.cursor/team.json'
if (-not (Test-Path -LiteralPath $teamPath)) { Fail "Thiếu $teamPath" }
$team = (Read-Utf8 $teamPath) | ConvertFrom-Json
$first = ''
if ($nguoi -match '^\s*([^\s(]+)') { $first = $Matches[1] }
$member = $null
foreach ($m in @($team.members)) {
  $a = [string](Get-Prop $m 'agent' (Get-Prop $m 'id' ''))
  if (($first -ieq $a) -or ($first -ieq [string](Get-Prop $m 'id' '')) -or ($first -ieq [string](Get-Prop $m 'name' ''))) { $member = $m; break }
}
if ($null -eq $member) { Fail "Người nhận '$nguoi' không có trong .cursor/team.json." }
$agent = [string](Get-Prop $member 'agent' (Get-Prop $member 'id' ''))
$name = [string](Get-Prop $member 'name' $agent)
$role = [string](Get-Prop $member 'role' '')
$ro = ([bool](Get-Prop $member 'readonly' $false)) -or ($kind -eq 'review')
$dispatch = Get-Prop $member 'dispatch' $null
$extraAllow = @(Get-Prop $dispatch 'allowedTools' @())
$extraDeny = @(Get-Prop $dispatch 'denyEdit' @())
if ($ro) { $extraAllow = @($extraAllow | Where-Object { ([string]$_) -notmatch 'commit|add|switch|checkout|wsl|make|restore|stash|merge' }) }
if (([bool](Get-Prop $member 'readonly' $false)) -and ($kind -ne 'review')) { Fail ('Thành viên ' + $agent + ' chỉ đọc; chỉ giao được phiếu loại review.') 3 }

# runner / model
$runnerUse = $Runner
$modelHint = ''
if ($rm) {
  $parts = $rm -split '/'
  if (-not $runnerUse -and $parts.Count -ge 1) { $runnerUse = $parts[0].Trim().ToLowerInvariant() }
  if ($parts.Count -ge 2) { $modelHint = $parts[1].Trim() }
}
if ($runnerUse -eq 'agy') { $runnerUse = 'antigravity' }
if (@('claude', 'antigravity') -notcontains $runnerUse) { Fail "Chưa xác định runner. Dùng -Runner claude|antigravity hoặc điền dòng 'Runner / model gợi ý' của phiếu." }
$modelUse = $Model
if (-not $modelUse -and $runnerUse -eq 'claude' -and $modelHint -match '^(opus|sonnet|haiku|claude-[a-z0-9.\-]+)$') { $modelUse = $modelHint }
$modelShown = $modelUse
if (-not $modelShown) { $modelShown = '(theo agent: ' + [string](Get-Prop (Get-Prop $member 'tools' $null) $(if ($runnerUse -eq 'claude') { 'claude' } else { 'antigravity' }) 'inherit') + ')' }

Write-Host ('Phiếu     : ' + $ma + '  [' + $kind + ']  ' + $phieuRel)
Write-Host ('Mức       : ' + $muc + $(if ($mucStated) { '' } else { '  (phiếu không ghi)' }))
if (-not $mucStated) { Write-Host ('Cảnh báo  : phiếu không có dòng "| Mức | Mn — lý do |" hoặc giá trị không đọc được ("' + $mucRaw + '"); coi như M3 (QĐ-053).') -ForegroundColor Yellow }
Write-Host ('Người nhận: ' + $name + ' (' + $agent + ', ' + $role + ')   chỉ đọc: ' + $ro)
Write-Host ('Runner    : ' + $runnerUse + '   model: ' + $modelShown + $(if ($DryRun) { '   [DRY RUN]' } else { '' }))
if ($DryRun) { Write-Host 'Kiểm tra điều kiện chạy:' }

# --- 2. Điều kiện chạy (từ chối nếu chưa đủ) ---------------------------------
if ($status -ne 'đã duyệt' -and $status -ne 'lỗi') { Policy ("phiếu chưa được duyệt: Trạng thái = '" + $status + "' (cần 'đã duyệt'). Lang duyệt đợt phiếu bằng /po-chot, Quân ghi trạng thái.") }
if ($duyet -notmatch 'Lang' -or $duyet -match '[<>]' -or $duyet -match '(?i)ví dụ|chưa') { Policy ("thiếu xác nhận của Lang ở dòng 'Duyệt bởi' (hiện: '" + $duyet + "').") }
if (($archField -match '^(có|co)') -and ($kind -ne 'de-xuat-kt')) { Policy "phiếu chạm kiến trúc mức hệ thống nên chỉ được là phiếu đề xuất kiến trúc (Loại phiếu = de-xuat-kt, chỉ ghi docs/DE-XUAT-KT-*.md). Không được code." }
if (($archField -notmatch '^(không|khong|có|co)')) { Policy "dòng 'Chạm kiến trúc hệ thống' phải ghi 'không' hoặc 'có' (chưa chắc thì ghi 'có')." }
if ($kind -eq 'code') {
  # QĐ-053: phiếu kèm theo mức của phiếu code. M0: không đòi; M1: chỉ review; M2, M3, M4: review và kiểm thử.
  $needPairs = @()
  if ($muc -ne 'M0') { $needPairs += , @('review', $revField) }
  if ($muc -ne 'M0' -and $muc -ne 'M1') { $needPairs += , @('kiểm thử', $tstField) }
  foreach ($pair in $needPairs) {
    $ref = [string]$pair[1]
    if (-not $ref -or $ref -match '^(không|khong|-)$' -or $ref -match '[<>]') { Policy ("phiếu code mức " + $muc + " phải có " + $pair[0] + " kèm (điền mã phiếu ở dòng tương ứng).") }
    else {
      $found = $null
      foreach ($f in @(Get-ChildItem -LiteralPath $ticketDir -Filter '*.md' -File)) {
        if ($f.Name -like '*.ketqua.md' -or $f.Name -like '_*' -or $f.Name -like 'KE-HOACH*') { continue }
        if ((Get-FieldRaw (Read-Utf8 $f.FullName) 'Mã') -ieq $ref) { $found = $f.FullName; break }
      }
      if (-not $found) { Policy ("không thấy phiếu " + $pair[0] + " kèm '" + $ref + "' trong " + (Split-Path -Leaf $ticketDir) + '.') }
    }
  }
}
if ($depField -and $depField -notmatch '^(không|khong|-)$') {
  foreach ($d in ($depField -split '[,; ]+')) {
    $d = $d.Trim(); if (-not $d) { continue }
    $depFile = $null
    foreach ($f in @(Get-ChildItem -LiteralPath $ticketDir -Filter '*.md' -File)) {
      if ($f.Name -like '*.ketqua.md' -or $f.Name -like '_*' -or $f.Name -like 'KE-HOACH*') { continue }
      if ((Get-FieldRaw (Read-Utf8 $f.FullName) 'Mã') -ieq $d) { $depFile = $f.FullName; break }
    }
    if (-not $depFile) { Policy ("không thấy phiếu phụ thuộc '" + $d + "'."); continue }
    $ds = (Get-FieldRaw (Read-Utf8 $depFile) 'Trạng thái').ToLowerInvariant()
    if (($ds -ne 'đã trả kết quả') -and ($ds -ne 'xong')) { Policy ("phiếu phụ thuộc " + $d + " chưa xong (Trạng thái = '" + $ds + "').") }
  }
}
# QĐ-030 (Lang 18/12/2026): làm thẳng trên main, không tách nhánh feature/*, không merge.
if ($branch -ne 'main') {
  if ($kind -ne 'review') { Policy ("dòng 'Nhánh' phải là 'main' (đang là '" + $branch + "'): từ 18/12/2026 làm thẳng trên main, không tách nhánh (QĐ-030, QUY-TRINH-PO.md §3.7).") }
}
if ($commitMsg -match '[<>]' -and $kind -eq 'code') { Policy "dòng 'Thông điệp commit' còn là mẫu." }

# phạm vi file
$allowed = @(Get-Items (Get-Section $raw 'Được sửa'))
$forbiddenTicket = @(Get-Items (Get-Section $raw 'Cấm sửa'))
if ($kind -eq 'de-xuat-kt') { $allowed = @('docs/DE-XUAT-KT-*.md') }
if ($kind -eq 'kiem-thu') { $allowed = @('docs/BAO-CAO-*.md') + @($allowed | Where-Object { $_ -like 'docs/BAO-CAO-*' }) }
if ($ro) { $allowed = @() }
$hardForbidden = @('thirdparty/', 'docs/ARCHITECTURE.md', 'docs/DESIGN-*', '.git/', '00_quan-ly/doi-ngu/', '00_quan-ly/scripts/', '.cursor/', '.claude/', '.agents/', 'AGENTS.md', 'CLAUDE.md', 'GEMINI.md', '00_quan-ly/TRANG-THAI.md', '00_quan-ly/CAN-PO-CHOT.md', '00_quan-ly/quyet-dinh.md', '00_quan-ly/ke-hoach.md', '00_quan-ly/phan-cong.md', '00_quan-ly/nhat-ky.md', '00_quan-ly/giao-viec/')
if (-not $ro -and $allowed.Count -eq 0) { Policy "mục 'Được sửa' của phiếu không liệt kê file/thư mục nào (đặt trong dấu huyền ngược)." }
foreach ($a in $allowed) { if (Test-Match $a $hardForbidden) { Policy ("mục 'Được sửa' chứa đường dẫn bị cấm cứng: " + $a) } }

# khóa test
$needTest = ($testField -match '^(có|co)')
$lockFile = Join-Path (Join-Path $Root '00_quan-ly/giao-viec/log') '.test-lock'
if ($needTest -and (Test-Path -LiteralPath $lockFile)) {
  $lk = (Read-Utf8 $lockFile).Trim()
  $lpid = 0; if ($lk -match '^(\d+)\|') { $lpid = [int]$Matches[1] }
  if ($lpid -gt 0 -and (Get-Process -Id $lpid -ErrorAction SilentlyContinue)) { Policy ("đang có phiếu khác chạy test (" + $lk + "). Không chạy test song song; chờ phiếu đó xong.") 4  }
  else { if (-not $DryRun) { Remove-Item -LiteralPath $lockFile -Force } }
}

# CLI
$exeName = 'claude'; if ($runnerUse -eq 'antigravity') { $exeName = 'agy' }
$exePath = $null; $viaPs1 = $false
$cmd = Get-Command $exeName -CommandType Application -ErrorAction SilentlyContinue | Where-Object { ($_.Source -match '\.(exe|cmd|bat)$') -or ($env:OS -ne 'Windows_NT') } | Select-Object -First 1
if ($cmd) { $exePath = $cmd.Source }
else {
  $cs = Get-Command $exeName -CommandType ExternalScript -ErrorAction SilentlyContinue | Select-Object -First 1
  if ($cs) { $exePath = $cs.Source; $viaPs1 = $true }
}
if (-not $exePath) {
  if ($runnerUse -eq 'claude') { Write-Host 'Không tìm thấy lệnh "claude". Cài: irm https://claude.ai/install.ps1 | iex  (hoặc npm i -g @anthropic-ai/claude-code), rồi chạy "claude" và /login bằng tài khoản cá nhân.' -ForegroundColor Yellow }
  else { Write-Host 'Không tìm thấy lệnh "agy". Cài: irm https://antigravity.google/cli/install.ps1 | iex, rồi chạy "agy" một lần để đăng nhập.' -ForegroundColor Yellow }
  if (-not $DryRun) { exit 2 }
}
$apiKeyScopes = @()
foreach ($sc in @('Process', 'User', 'Machine')) { if ([Environment]::GetEnvironmentVariable('ANTHROPIC_API_KEY', $sc)) { $apiKeyScopes += $sc } }
if ($runnerUse -eq 'claude' -and $apiKeyScopes.Count -gt 0) {
  Write-Host ('CẢNH BÁO: biến ANTHROPIC_API_KEY đang được đặt (' + ($apiKeyScopes -join ', ') + '). Claude Code sẽ dùng khóa này thay vì tài khoản cá nhân đã đăng nhập (khóa công ty đã hết tiền).') -ForegroundColor Yellow
  if ($GiuApiKey) { Write-Host '  -GiuApiKey: GIỮ biến này cho lần chạy.' -ForegroundColor Yellow } else { Write-Host '  Script sẽ GỠ ANTHROPIC_API_KEY và ANTHROPIC_AUTH_TOKEN khỏi tiến trình con (chỉ trong lần chạy này).' }
}

# git
$gtop = Git-In $Root @('rev-parse', '--show-toplevel')
if ($gtop.Code -ne 0) { Fail 'Thư mục dự án không phải repo git.' }
$curBranch = (Git-In $Root @('branch', '--show-current')).Out.Trim()
$useWt = $false
if (($Worktree -or ($wtField -match '^(có|co)')) -and ($kind -ne 'review')) { Policy 'không dùng worktree: từ 18/12/2026 làm thẳng trên main (QĐ-030), main không checkout được ở hai thư mục; ghi Worktree = không và chạy các phiếu tuần tự.' }
$wtPath = Join-Path (Join-Path (Split-Path -Parent $Root) 'ccplatform-wt') $safeId
$workDir = $Root
if ($useWt) { $workDir = $wtPath }
$branchExists = $false
if ($branch -and $kind -ne 'review') {
  $branchExists = ((Git-In $Root @('rev-parse', '--verify', '--quiet', ('refs/heads/' + $branch))).Code -eq 0)
  if (-not $branchExists) {
    if ($kind -eq 'kiem-thu') { Policy ("nhánh '" + $branch + "' chưa tồn tại: phiếu kiểm thử phải chạy trên nhánh của phiếu code.") }
    if ((Git-In $Root @('rev-parse', '--verify', '--quiet', ('refs/heads/' + $base))).Code -ne 0) { Policy ("nhánh gốc '" + $base + "' không tồn tại.") }
  }
}
if (-not $useWt -and $kind -ne 'review') {
  $d1 = Git-In $Root @('diff', '--quiet'); $d2 = Git-In $Root @('diff', '--cached', '--quiet')
  if (($d1.Code -ne 0) -or ($d2.Code -ne 0)) { Policy 'cây làm việc có thay đổi chưa commit ở file đã theo dõi; commit trước khi chạy phiếu (QĐ-030: không còn worktree).' 4 }
}
# nhánh đã được checkout ở một worktree khác (vd phiếu kiểm thử/sửa tiếp trên nhánh của phiếu code): dùng lại worktree đó
if ($useWt -and $branchExists) {
  $curP = ''; $wtExisting = $null
  foreach ($ln in ((Git-In $Root @('worktree', 'list', '--porcelain')).Out -split $LF)) {
    if ($ln -like 'worktree *') { $curP = $ln.Substring(9).Trim() }
    elseif ($ln.Trim() -eq ('branch refs/heads/' + $branch)) { $wtExisting = $curP }
  }
  if ($wtExisting) {
    $a1 = $wtExisting.Replace('\', '/').TrimEnd('/'); $a2 = $Root.Replace('\', '/').TrimEnd('/')
    if ($a1 -ine $a2) { $wtPath = $wtExisting; $workDir = $wtPath; Write-Host ('Dùng lại worktree đã có của nhánh: ' + $wtPath) }
  }
}
if ($useWt -and $branchExists -and $curBranch -eq $branch -and -not (Test-Path -LiteralPath $wtPath)) { Policy ("nhánh '" + $branch + "' đang được checkout ở thư mục chính; không thể tạo worktree cho cùng nhánh.") 4 }

# --- 3. Lời nhắc và lệnh -----------------------------------------------------
$defRel = '.claude/agents/' + $agent + '.md'
if ($runnerUse -eq 'antigravity') { $defRel = '.agents/agents/' + $agent + '.md' }
$wslDir = To-Wsl $workDir
$prompt = "You are team member '" + $agent + "' (" + $kind + " ticket) of the C++17 project ccplatform. Follow your agent definition in " + $defRel + " and AGENTS.md. " +
  "Read the task ticket at " + $phieuRel + " (UTF-8 Vietnamese text); it is self-contained and approved by the product owner. Carry out its step-by-step plan exactly and stop at its stop conditions. " +
  "Working directory: " + $workDir + ". In ticket commands replace {WSL_DIR} with " + $wslDir + ". " +
  "Edit only the files the ticket allows; never edit docs/ARCHITECTURE.md, docs/DESIGN-*, thirdparty/, the 00_quan-ly management files, nor .cursor, .claude, .agents. Do not edit the ticket itself. Do not write 00_quan-ly/nhat-ky.md (the team no longer keeps that journal; git log is the journal). " +
  $(if ($mucStated) { "This ticket's complexity level is " + $muc + " (QUY-TRINH-PO.md section 3.8): do the work at exactly that level; do not add an LLD, review rounds or test runs beyond it. " } else { "The ticket states no complexity level: do exactly what the ticket asks; do not add an LLD, review rounds or test runs beyond it. " }) +
  "Never push, merge, rebase, reset, amend, tag or delete branches. " + $(if ($ro) { "You are read-only for this ticket: write no files and make no commits; return the full report in your reply. " } else { "Work directly on the main branch: do not create or switch branches. Commit locally on main with message '<Module>: summary' and a final trailer line 'Agent: " + $agent + "'. " }) +
  "If the work would change system-level architecture, stop and say so in your report. Run tests only through the WSL commands listed in the ticket; test, asan and tsan may run at the same time, but never start a second run of the same configuration in this checkout and never more than one demo_server/demo_client pair (fixed ports 3388/3399). " +
  "Reply in Vietnamese using the report format in 00_quan-ly/doi-ngu/_chung.md; your final reply is saved as the ticket result."
$argv = @()
$denyBash = @('Bash(git push:*)', 'Bash(git remote:*)', 'Bash(git rebase:*)', 'Bash(git reset:*)', 'Bash(git filter-branch:*)', 'Bash(git merge:*)', 'Bash(git tag:*)', 'Bash(git clean:*)', 'Bash(git branch -D:*)', 'Bash(git branch -d:*)', 'Bash(git commit --amend:*)', 'Bash(git worktree:*)', 'Bash(git switch:*)', 'Bash(git checkout:*)', 'Bash(git branch -m:*)')
if ($runnerUse -eq 'claude') {
  $deny = @('Edit(./thirdparty/**)', 'Edit(./.git/**)', 'Edit(./docs/ARCHITECTURE.md)', 'Edit(./docs/DESIGN-*.md)', 'Edit(./00_quan-ly/**)', 'Edit(./.cursor/**)', 'Edit(./.claude/**)', 'Edit(./.agents/**)', 'Edit(./AGENTS.md)', 'Edit(./CLAUDE.md)', 'Edit(./GEMINI.md)') + $denyBash
  foreach ($d in $extraDeny) { $deny += ('Edit(./' + ([string]$d).Trim('/', '\') + '/**)') }
  $allow = @('Read', 'Grep', 'Glob')
  if (-not $ro) { $allow += @('Edit', 'Write') }
  foreach ($x in $extraAllow) { if ($ro -or $kind -ne 'review') { $allow += [string]$x } }
  if ($ro -and $extraAllow.Count -eq 0) { $allow += @('Bash(git status:*)', 'Bash(git diff:*)', 'Bash(git log:*)', 'Bash(git show:*)', 'Bash(git branch:*)') }
  $permMode = 'acceptEdits'; if ($ro) { $permMode = 'dontAsk' }
  $argv = @('-p', $prompt, '--agent', $agent, '--output-format', 'json', '--permission-mode', $permMode, '--allowedTools', (($allow | Select-Object -Unique) -join ','))
  if ($modelUse) { $argv += @('--model', $modelUse) }
  if ($MaxTurns -gt 0) { $argv += @('--max-turns', [string]$MaxTurns) }
  if ($MaxBudgetUsd -gt 0) { $argv += @('--max-budget-usd', $MaxBudgetUsd.ToString($inv)) }
  $argv += '--disallowedTools'
  $argv += $deny
} else {
  $argv = @('-p', $prompt, '--agent', $agent, '--output-format', 'json', '--print-timeout', ([string]$TimeoutMinutes + 'm'), '--mode', $AgyMode)
  if ($ro) { $argv = @('-p', $prompt, '--agent', $agent, '--output-format', 'json', '--print-timeout', ([string]$TimeoutMinutes + 'm'), '--mode', 'plan') }
  if ($modelUse) { $argv += @('--model', $modelUse) }
}
$shown = $exeName + ' ' + (($argv | ForEach-Object { Quote-Arg ([string]$_) }) -join ' ')

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$logFull = Join-Path $logDir ($safeId + '-' + $stamp + '.log')
$logRel = $logFull.Substring($rootPrefix.Length).Replace('\', '/')
$ketquaFull = [IO.Path]::ChangeExtension($phieuFull, $null).TrimEnd('.') + '.ketqua.md'
$ketquaRel = $ketquaFull.Substring($rootPrefix.Length).Replace('\', '/')

Write-Host ''
Write-Host ('Nhánh     : ' + $(if ($kind -eq 'review') { '(không chuyển nhánh; đọc diff bằng git)' } else { $branch + '  (làm thẳng trên main, không tách nhánh — QĐ-030)' }))
Write-Host ('Thư mục   : ' + $workDir + $(if ($useWt) { '  [git worktree]' } else { '' }))
Write-Host ('Được sửa  : ' + $(if ($ro) { '(chỉ đọc)' } else { $allowed -join ', ' }))
Write-Host ('Chạy test : ' + $(if ($needTest) { 'có (giữ khóa .test-lock)' } else { 'không' }) + '   Cổng PO chạm: ' + $gateField)
Write-Host ('Log       : ' + $logRel)
Write-Host ('Kết quả   : ' + $ketquaRel)
Write-Host ('Lệnh      : ' + $shown)
if ($runnerUse -eq 'antigravity') { Write-Host 'Lưu ý agy  : cờ lấy từ tài liệu Antigravity CLI, CHƯA chạy thử trên máy này; chế độ accept-edits vẫn hỏi trước khi chạy lệnh terminal (git, wsl) nên dùng -TuCommit hoặc --mode auto (-AgyMode auto).' -ForegroundColor Yellow }
if ($DryRun) {
  Write-Host ''
  $dlDir = $workDir
  $dlPath = Join-Path $logDir (Get-LockName $dlDir)
  if (Test-Path -LiteralPath $dlPath) {
    $own = Get-LockOwner $dlPath
    if (Test-LockAlive $own) { Write-Host ('[DRY] Thư mục làm việc đang bị khóa bởi lần chạy khác: ' + $own + ' (chạy thật sẽ bị TỪ CHỐI, hoặc chờ nếu có -Cho).') -ForegroundColor Yellow }
    else { Write-Host ('[DRY] Có khóa cũ (tiến trình đã kết thúc): ' + $own + ' — sẽ tự xóa khi chạy thật.') }
  } else { Write-Host '[DRY] Thư mục làm việc không bị khóa.' }
  if ($script:problems.Count -gt 0) { Write-Host ('[DRY] Có ' + $script:problems.Count + ' vấn đề; chạy thật sẽ bị TỪ CHỐI cho tới khi xử lý xong.') -ForegroundColor Yellow }
  else { Write-Host '[DRY] Đủ điều kiện chạy thật.' }
  Write-Host '[DRY] Không ghi file, không chạy CLI.'
  exit 0
}
if (-not $exePath) { exit 2 }

# --- 4. Chuẩn bị nhánh / worktree, khóa test ---------------------------------
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$dirLockPath = Join-Path $logDir (Get-LockName $workDir)
$dirLockHeld = $false
$script:lockOwner = ''
if (-not (Enter-DirLock $dirLockPath $workDir ([bool]$Cho) 240)) {
  Write-Host ''
  Write-Host ('TỪ CHỐI: thư mục làm việc ' + $workDir + ' đang có phiếu khác chạy (' + $script:lockOwner + ').') -ForegroundColor Red
  Write-Host 'Không chạy hai phiếu song song trong cùng một thư mục. Chờ phiếu kia xong, hoặc dùng -Cho để chờ (QĐ-030: không còn worktree).' -ForegroundColor Red
  exit 4
}
$dirLockHeld = $true
Write-Host ('Khóa      : đã khóa thư mục làm việc ' + $workDir)
$lockHeld = $false
if ($needTest) { [IO.File]::WriteAllText($lockFile, ([string]$PID + '|' + $ma + '|' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss')), $Utf8NoBom); $lockHeld = $true }
function Release-Lock {
  if ($lockHeld -and (Test-Path -LiteralPath $lockFile)) { Remove-Item -LiteralPath $lockFile -Force -ErrorAction SilentlyContinue }
  if ($dirLockHeld) { Exit-DirLock $dirLockPath; $dirLockHeld = $false }
}
try {
  if ($kind -ne 'review') {
    if ($useWt) {
      if (Test-Path -LiteralPath $wtPath) {
        $cb = (Git-In $wtPath @('branch', '--show-current')).Out.Trim()
        if ($cb -ne $branch) { Release-Lock; Fail ("Worktree $wtPath đang ở nhánh '" + $cb + "', không phải '" + $branch + "'.") 4 }
      } else {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $wtPath) | Out-Null
        if ($branchExists) { $g = Git-In $Root @('worktree', 'add', $wtPath, $branch) } else { $g = Git-In $Root @('worktree', 'add', '-b', $branch, $wtPath, $base) }
        if ($g.Code -ne 0) { Release-Lock; Fail ('git worktree add lỗi: ' + $g.Out) 4 }
        Write-Host ('Đã tạo worktree ' + $wtPath + ' (nhánh ' + $branch + ').')
      }
      # bộ đội ngũ chưa được commit => chép bản hiện có sang worktree (chỉ file chưa có)
      foreach ($it in @('AGENTS.md', 'CLAUDE.md', 'GEMINI.md')) { $s = Join-Path $Root $it; $t = Join-Path $wtPath $it; if ((Test-Path -LiteralPath $s) -and -not (Test-Path -LiteralPath $t)) { Copy-Item -LiteralPath $s -Destination $t } }
      foreach ($it in @('.cursor', '.claude', '.agents', '00_quan-ly')) {
        $s = Join-Path $Root $it
        if (Test-Path -LiteralPath $s) { & robocopy $s (Join-Path $wtPath $it) /E /XC /XN /XO /XD log _luu-tru /NFL /NDL /NJH /NJS /NP | Out-Null }
      }
      $global:LASTEXITCODE = 0
    } elseif ($curBranch -ne $branch) {
      if ($branchExists) { $g = Git-In $Root @('switch', $branch) } else { $g = Git-In $Root @('switch', '-c', $branch, $base) }
      if ($g.Code -ne 0) { Release-Lock; Fail ('git switch lỗi: ' + $g.Out) 4 }
      Write-Host ('Đã chuyển sang nhánh ' + $branch + '.')
    }
  }
  $headBefore = (Git-In $workDir @('rev-parse', 'HEAD')).Out.Trim()
  $kitPaths = @('00_quan-ly/doi-ngu', '00_quan-ly/scripts', '.cursor', '.claude', '.agents', 'AGENTS.md', 'CLAUDE.md', 'GEMINI.md', 'thirdparty', 'docs/ARCHITECTURE.md') | ForEach-Object { Join-Path $workDir $_ }
  # TRANG-THAI.md được script ghi (kể cả từ worktree khác) nên KHÔNG nằm trong chữ ký; nó được kiểm bằng băm nội dung + lọc dòng do script ghi.
  # nhat-ky.md: script không còn ghi (QĐ-051) nên nằm trong chữ ký như các file quản lý khác; agent sửa nó là vi phạm.
  $mgmt = @('CAN-PO-CHOT.md', 'quyet-dinh.md', 'ke-hoach.md', 'phan-cong.md', 'nhat-ky.md') | ForEach-Object { Join-Path (Join-Path $workDir '00_quan-ly') $_ }
  $runnerMgmt = @('TRANG-THAI.md') | ForEach-Object { Join-Path (Join-Path $workDir '00_quan-ly') $_ }
  $rmBefore = @{}
  foreach ($rp in $runnerMgmt) { $rmBefore[$rp] = $(if (Test-Path -LiteralPath $rp) { Read-Utf8 $rp } else { $null }) }
  $sigBefore = Get-DirSig ($kitPaths + $mgmt)
  $untrBefore = @((Git-In $workDir @('status', '--porcelain', '--untracked-files=all')).Out -split $LF | Where-Object { $_ })

  # --- 5. Chạy -----------------------------------------------------------------
  $psi = New-Object System.Diagnostics.ProcessStartInfo
  if ($viaPs1) {
    $psi.FileName = (Get-Process -Id $PID).Path
    $psi.Arguments = '-NoProfile -ExecutionPolicy Bypass -File ' + (Quote-Arg $exePath) + ' ' + (($argv | ForEach-Object { Quote-Arg ([string]$_) }) -join ' ')
  } else {
    $psi.FileName = $exePath
    $psi.Arguments = (($argv | ForEach-Object { Quote-Arg ([string]$_) }) -join ' ')
  }
  $psi.WorkingDirectory = $workDir
  $psi.UseShellExecute = $false
  $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true; $psi.RedirectStandardInput = $true
  $psi.CreateNoWindow = $true
  $psi.StandardOutputEncoding = $Utf8NoBom; $psi.StandardErrorEncoding = $Utf8NoBom
  if ($runnerUse -eq 'claude' -and -not $GiuApiKey) {
    foreach ($ev in @('ANTHROPIC_API_KEY', 'ANTHROPIC_AUTH_TOKEN')) { if ($psi.EnvironmentVariables.ContainsKey($ev)) { $psi.EnvironmentVariables.Remove($ev) } }
  }
  $setStatus = { param([string]$v)
    $wl = Enter-WriteLock
    try {
    $r2 = Read-Utf8 $phieuFull
    $rx = New-Object System.Text.RegularExpressions.Regex('(?m)^(\|\s*Trạng thái\s*\|\s*)(.*?)(\s*\|\s*)$')
    $m2 = $rx.Match($r2)
    if ($m2.Success) { $g2 = $m2.Groups[2]; [IO.File]::WriteAllText($phieuFull, ($r2.Substring(0, $g2.Index) + $v + $r2.Substring($g2.Index + $g2.Length)), $Utf8NoBom) }
    } finally { if ($wl) { Exit-WriteLock } }
  }
  & $setStatus 'đang chạy'
  Write-Host ''
  Write-Host ('Đang chạy ' + $runnerUse + '... (tối đa ' + $TimeoutMinutes + ' phút; có thể mất vài phút)')
  $started = Get-Date
  $timedOut = $false; $stdout = ''; $stderr = ''; $exit = -1
  try {
    $p = [System.Diagnostics.Process]::Start($psi)
    $p.StandardInput.Close()
    $tOut = $p.StandardOutput.ReadToEndAsync(); $tErr = $p.StandardError.ReadToEndAsync()
    if (-not $p.WaitForExit($TimeoutMinutes * 60 * 1000)) {
      $timedOut = $true
      # Dừng CẢ CÂY tiến trình: $p thường chỉ là lớp vỏ (cmd/ps1) của CLI; Kill() một mình để node/wsl con chạy tiếp và commit sau giờ hết hạn.
      try { & taskkill.exe /PID $p.Id /T /F 2>&1 | Out-Null } catch { }
      $global:LASTEXITCODE = 0
      try { if (-not $p.HasExited) { $p.Kill() } } catch { }
    }
    $p.WaitForExit()
    $stdout = $tOut.Result; $stderr = $tErr.Result; $exit = $p.ExitCode
  } catch { $stderr = $_.Exception.Message }
  $secs = [math]::Round(((Get-Date) - $started).TotalSeconds, 1)

  # --- 6. Phân tích đầu ra -----------------------------------------------------
  $response = $stdout.Trim(); $okRun = ($exit -eq 0 -and -not $timedOut); $meta = @()
  $json = $null
  try { $json = $stdout | ConvertFrom-Json } catch { $json = $null }
  if ($null -ne $json) {
    if ($runnerUse -eq 'claude') {
      $rr = Get-Prop $json 'result' $null; if ($null -ne $rr) { $response = [string]$rr }
      if ([bool](Get-Prop $json 'is_error' $false)) { $okRun = $false }
      $v = Get-Prop $json 'session_id' ''; if ($v) { $meta += ('session_id: ' + $v) }
      $v = Get-Prop $json 'num_turns' $null; if ($null -ne $v) { $meta += ('số lượt: ' + $v) }
      $v = Get-Prop $json 'total_cost_usd' $null; if ($null -ne $v) { $meta += ('chi phí ước tính (USD): ' + $v) }
    } else {
      $rr = Get-Prop $json 'response' $null; if ($null -ne $rr) { $response = [string]$rr }
      $st = [string](Get-Prop $json 'status' '')
      if ($st -and $st -ne 'SUCCESS') { $okRun = $false; $er = Get-Prop $json 'error' ''; if ($er) { $response = 'LỖI (' + $st + '): ' + $er + $LF + $LF + $response } }
      $v = Get-Prop $json 'conversation_id' ''; if ($v) { $meta += ('conversation_id: ' + $v) }
      $v = Get-Prop $json 'num_turns' $null; if ($null -ne $v) { $meta += ('số lượt: ' + $v) }
    }
  }
  if ($timedOut) { $response = 'QUÁ THỜI GIAN (' + $TimeoutMinutes + ' phút), đã dừng tiến trình.' + $LF + $LF + $response }
  if (-not $okRun -and $stderr.Trim()) { $response += $LF + $LF + 'stderr:' + $LF + $BT + $BT + $BT + $LF + $stderr.Trim() + $LF + $BT + $BT + $BT }

  # --- 7. Kiểm tra phạm vi, commit ----------------------------------------------
  $violations = @(); $warnings = @()
  # Chụp trạng thái NGAY sau khi CLI kết thúc, TRƯỚC khi script ghi log/ketqua/trạng thái/TRANG-THAI của chính nó.
  $sigAfter = Get-DirSig ($kitPaths + $mgmt)
  if ($sigBefore -ne $sigAfter) { $violations += 'Đã sửa file bị cấm cứng (bộ đội ngũ, thirdparty, ARCHITECTURE.md hoặc file quản lý của Quân).' }
  # TRANG-THAI.md: chỉ bỏ qua dòng do chay-phieu.ps1 ghi (dòng kết thúc bằng tên script hoặc chứa đường dẫn log của lần chạy);
  # mọi thay đổi khác (agent tự sửa) vẫn bị coi là vi phạm.
  $runnerLineRx = 'chay-phieu\.ps1|00_quan-ly/giao-viec/log/|^\(Mỗi dòng do script ghi sau mỗi lần chạy một phiếu'
  foreach ($rp in $runnerMgmt) {
    $beforeTxt = $rmBefore[$rp]
    $afterTxt = $(if (Test-Path -LiteralPath $rp) { Read-Utf8 $rp } else { $null })
    if ($beforeTxt -eq $afterTxt) { continue }
    if ($null -eq $afterTxt) { $violations += ('File quản lý bị xóa: ' + (Split-Path -Leaf $rp)); continue }
    $lb = @(); if ($null -ne $beforeTxt) { $lb = @($beforeTxt -split $LF | Where-Object { $_ -notmatch $runnerLineRx }) }
    $la = @($afterTxt -split $LF | Where-Object { $_ -notmatch $runnerLineRx })
    if (($lb -join $LF) -ne ($la -join $LF)) { $violations += ('File quản lý bị sửa ngoài các dòng do script ghi: 00_quan-ly/' + (Split-Path -Leaf $rp)) }
  }
  $headAfter = (Git-In $workDir @('rev-parse', 'HEAD')).Out.Trim()
  $changed = @()
  $stAfter = @((Git-In $workDir @('status', '--porcelain', '--untracked-files=all')).Out -split $LF | Where-Object { $_ })
  foreach ($ln in $stAfter) {
    if ($untrBefore -contains $ln) { continue }
    $pth = $ln.Substring(3); if ($pth -like '* -> *') { $pth = ($pth -split ' -> ')[-1] }
    $pth = $pth.Trim('"').Replace('\', '/')
    if ($pth -like '00_quan-ly/giao-viec/*' -or $pth -eq '00_quan-ly/TRANG-THAI.md' -or $pth -eq '00_quan-ly/nhat-ky.md') { continue }
    $changed += $pth
  }
  $committedFiles = @()
  if ($headAfter -ne $headBefore) {
    $committedFiles = @((Git-In $workDir @('diff', '--name-only', $headBefore, $headAfter)).Out -split $LF | Where-Object { $_ })
    foreach ($h in @((Git-In $workDir @('rev-list', ($headBefore + '..' + $headAfter))).Out -split $LF | Where-Object { $_ })) {
      $body = (Git-In $workDir @('log', '-1', '--format=%B', $h)).Out
      $subj = ($body -split $LF)[0]
      if ($subj -notmatch '^[A-Za-z][A-Za-z0-9 _/.+-]{0,40}: .+') { $warnings += ('commit ' + $h.Substring(0, 7) + ' không theo mẫu "<Module>: tóm tắt": ' + $subj) }
      if ($body -notmatch ('(?m)^Agent:\s*' + [regex]::Escape($agent) + '\s*$')) { $warnings += ('commit ' + $h.Substring(0, 7) + ' thiếu dòng "Agent: ' + $agent + '"') }
    }
  }
  $branchNow = (Git-In $workDir @('branch', '--show-current')).Out.Trim()
  if ($kind -ne 'review' -and $branchNow -ne $branch) { $violations += ("Nhánh hiện tại là '" + $branchNow + "', không phải '" + $branch + "'.") }
  if ($ro -and ($changed.Count -gt 0 -or $headAfter -ne $headBefore)) { $violations += 'Phiếu chỉ đọc nhưng cây làm việc/lịch sử git bị thay đổi.' }
  foreach ($f in (@($changed) + @($committedFiles) | Select-Object -Unique)) {
    if ($f -like '00_quan-ly/giao-viec/*') { continue }
    if ($f -match '^(\.agents|\.claude|\.cursor|00_quan-ly)/' -and ($untrBefore -join $LF) -match [regex]::Escape($f)) { continue }
    if (-not (Test-Match $f $allowed)) { $violations += ('File ngoài danh sách "Được sửa": ' + $f) }
    elseif (Test-Match $f $forbiddenTicket) { $violations += ('File nằm trong danh sách "Cấm sửa": ' + $f) }
    elseif (Test-Match $f $hardForbidden) { $violations += ('File bị cấm cứng: ' + $f) }
  }
  $commitNote = ''
  if ($TuCommit -and -not $ro -and $violations.Count -eq 0 -and $changed.Count -gt 0) {
    if (-not $commitMsg -or $commitMsg -match '[<>]' -or $commitMsg -notmatch '^[A-Za-z][A-Za-z0-9 _/.+-]{0,40}: .+') { $warnings += '-TuCommit: dòng "Thông điệp commit" không hợp lệ nên không commit.' }
    else {
      $ga = Git-In $workDir (@('add', '--') + $changed)
      $tmp = [IO.Path]::GetTempFileName()
      [IO.File]::WriteAllText($tmp, ($commitMsg + $LF + $LF + 'Agent: ' + $agent + $LF), $Utf8NoBom)
      $gc = Git-In $workDir @('commit', '-F', $tmp)
      Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue
      if ($gc.Code -eq 0) { $commitNote = 'Script đã commit: ' + $commitMsg } else { $warnings += ('-TuCommit lỗi: ' + $gc.Out) }
    }
  } elseif ($changed.Count -gt 0 -and -not $ro) { $warnings += ('Còn ' + $changed.Count + ' file thay đổi chưa commit (commit theo mẫu hoặc chạy lại với -TuCommit).') }

  $final = 'đã trả kết quả'
  if (-not $okRun) { $final = 'lỗi' }
  if ($violations.Count -gt 0) { $final = 'bị chặn' }

  # --- 8. Ghi log, kết quả, trạng thái ------------------------------------------
  $wlOut = Enter-WriteLock
  if (-not $wlOut) { $warnings += 'Không lấy được khóa ghi file quản lý; vẫn ghi (có thể xen với lần chạy khác).' }
  $logText = '# ' + $ma + ' — ' + $stamp + $LF + 'runner: ' + $runnerUse + ' ; model: ' + $modelShown + ' ; mã thoát: ' + $exit + ' ; ' + $secs + ' giây' + $LF + 'lệnh: ' + $shown + $LF + $LF + '--- stdout ---' + $LF + $stdout + $LF + '--- stderr ---' + $LF + $stderr + $LF
  [IO.File]::WriteAllText($logFull, $logText, $Utf8NoBom)
  $sec = New-Object System.Text.StringBuilder
  [void]$sec.Append('## Lần chạy ' + $started.ToString('yyyy-MM-dd HH:mm:ss', $inv) + ' — ' + $name + ' (' + $agent + ') — ' + $runnerUse + ' — ' + $final + $LF + $LF)
  [void]$sec.Append('- Model: ' + $modelShown + ' ; nhánh: ' + $(if ($kind -eq 'review') { '(chỉ đọc)' } else { $branchNow }) + ' ; thư mục: ' + $workDir + $LF)
  [void]$sec.Append('- Thời lượng: ' + $secs + ' giây ; mã thoát: ' + $exit + ' ; log: ' + $BT + $logRel + $BT + $LF)
  foreach ($x in $meta) { [void]$sec.Append('- ' + $x + $LF) }
  if ($commitNote) { [void]$sec.Append('- ' + $commitNote + $LF) }
  foreach ($x in $violations) { [void]$sec.Append('- **VI PHẠM: ' + $x + '**' + $LF) }
  foreach ($x in $warnings) { [void]$sec.Append('- Cảnh báo: ' + $x + $LF) }
  [void]$sec.Append($LF + '### Phản hồi' + $LF + $LF + $response.Trim() + $LF + $LF)
  $head = ''; $old = ''
  if (Test-Path -LiteralPath $ketquaFull) { $old = Read-Utf8 $ketquaFull } else { $head = '# Kết quả phiếu ' + $ma + $LF + $LF + '(File do chay-phieu.ps1 ghi nối tiếp; phiếu gốc: ' + $BT + $phieuRel + $BT + ')' + $LF + $LF }
  [IO.File]::WriteAllText($ketquaFull, $old + $head + $sec.ToString(), $Utf8NoBom)
  & $setStatus $final

  # Mutex giữ tên cũ ('...-nhat-ky-...') để vẫn loại trừ với bản script cũ; nay chỉ bảo vệ việc ghi TRANG-THAI.md (nhat-ky.md không còn ghi, QĐ-051).
  $mx = New-Object System.Threading.Mutex($false, ('ccplatform-nhat-ky-' + ($Root -replace '[^A-Za-z0-9]', '_')))
  $gotMx = $false
  try {
    try { $gotMx = $mx.WaitOne(60000) } catch [System.Threading.AbandonedMutexException] { $gotMx = $true }
    $short = $final + $(if ($violations.Count -gt 0) { ' (' + $violations.Count + ' vi phạm)' } else { '' })
    $tt = Join-Path $Root '00_quan-ly/TRANG-THAI.md'
    if (Test-Path -LiteralPath $tt) {
      $t = Read-Utf8 $tt
      $hdr = '## Nhật ký chạy phiếu (tự động, chay-phieu.ps1)'
      if ($t -notmatch [regex]::Escape($hdr)) { $t = $t.TrimEnd() + $LF + $LF + $hdr + $LF + '(Mỗi dòng do script ghi sau mỗi lần chạy một phiếu; Quân đọc rồi cập nhật bảng "Đang chạy".)' + $LF }
      $t = $t.TrimEnd() + $LF + '- ' + $started.ToString('yyyy-MM-dd HH:mm', $inv) + ' — ' + $ma + ' — ' + $name + ' — ' + $runnerUse + '/' + $modelShown + ' — ' + $short + ' — ' + $(if ($kind -eq 'review') { 'chỉ đọc' } else { $branchNow }) + ' — ' + $BT + $logRel + $BT + $LF
      [IO.File]::WriteAllText($tt, $t, $Utf8NoBom)
    }
  } finally { if ($gotMx) { $mx.ReleaseMutex() }; $mx.Dispose() }
  if ($wlOut) { Exit-WriteLock }

  Write-Host ''
  Write-Host ('Trạng thái : ' + $final + '   (' + $secs + ' giây, mã thoát ' + $exit + ')')
  Write-Host ('Kết quả    : ' + $ketquaRel)
  Write-Host ('Log        : ' + $logRel)
  if ($commitNote) { Write-Host $commitNote }
  foreach ($x in $violations) { Write-Host ('VI PHẠM    : ' + $x) -ForegroundColor Red }
  foreach ($x in $warnings) { Write-Host ('Cảnh báo   : ' + $x) -ForegroundColor Yellow }
  if ($useWt) { Write-Host ('Worktree   : ' + $workDir + '  (xóa khi xong: git worktree remove "' + $workDir + '" — việc này là G4, hỏi Quân/Lang trước)') }
  Release-Lock
  if ($violations.Count -gt 0) { exit 5 }
  if ($okRun) { exit 0 } else { exit 1 }
} finally { Release-Lock }
