<#
.SYNOPSIS
  Giao một phiếu việc cho một thành viên bằng công cụ khác (Claude Code, Antigravity, Cursor) chạy không tương tác.
.DESCRIPTION
  Cách dùng:  giao-viec.ps1 <id> <phieu.md>   (ví dụ: giao-viec.ps1 hung 00_quan-ly/giao-viec/20261215-01-hung.md)
  Các bước:
    1. Tra thành viên trong .cursor/team.json (theo agent hoặc id) và lấy "runner" (claude | antigravity | cursor).
    2. Chạy CLI của công cụ đó ở chế độ không tương tác, chọn đúng agent đã sinh bởi sinh-agent.ps1:
         claude : claude -p "<lời nhắc>" --agent <id> --output-format json --permission-mode ... --allowedTools ... --disallowedTools ...
         agy    : agy -p "<lời nhắc>" --agent <id> --output-format json --print-timeout <n>m [--mode accept-edits]
         cursor : cursor-agent -p "<lời nhắc>" [--force]    (CHƯA xác minh với tài liệu Cursor hiện hành; chọn vai bằng lời nhắc)
    3. Ghi phản hồi vào <phiếu>.ketqua.md (nối thêm mỗi lần chạy), đổi dòng "Trạng thái" trong phiếu.
       Không ghi 00_quan-ly/nhat-ky.md nữa (Lang 24/12/2026, QĐ-051: git log là nhật ký).
  Lời nhắc gửi cho CLI chỉ gồm ký tự ASCII (tên file phiếu + hướng dẫn); nội dung tiếng Việt do agent tự đọc từ file phiếu.
  Làm vậy để tránh lỗi mã hóa tham số dòng lệnh của Windows PowerShell 5.1.
  Đầu ra là UTF-8 không BOM. Tương thích Windows PowerShell 5.1.
  Nhiều việc song song: dùng giao-viec-nhieu.ps1 (cùng thư mục). Đây là công cụ nội bộ của Quân (mô hình Product Owner). HIỆN CHƯA DÙNG: mọi thành viên có runner = cursor và Quân giao bằng subagent trong Cursor cho đến khi Lang nói khác.
.PARAMETER Id
  Mã agent (quan, thao, dung, hung, long, van, tu, lan).
.PARAMETER Phieu
  Đường dẫn file phiếu (nằm trong thư mục dự án, tên không dấu, không có khoảng trắng).
.PARAMETER Runner
  Ghi đè công cụ chạy: claude | antigravity | cursor. Mặc định lấy "runner" của thành viên.
.PARAMETER DryRun
  Chỉ in lệnh sẽ chạy, không chạy, không ghi file nào.
.PARAMETER TimeoutMinutes
  Thời gian tối đa (mặc định 30 phút). Quá hạn thì dừng tiến trình.
.PARAMETER MaxTurns
  Chỉ Claude Code: số lượt tối đa (--max-turns). Mặc định 40.
.PARAMETER MaxBudgetUsd
  Chỉ Claude Code: trần chi phí ước tính (--max-budget-usd). 0 = không đặt.
.PARAMETER Root
  Thư mục gốc dự án. Mặc định: hai cấp trên thư mục script.
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\giao-viec.ps1 hung 00_quan-ly\giao-viec\20261215-01-hung.md -DryRun
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\giao-viec.ps1 -Id tu -Phieu 00_quan-ly/giao-viec/20261215-02-tu.md -Runner antigravity
#>
[CmdletBinding()]
param(
  [Parameter(Mandatory = $true, Position = 0)][string]$Id,
  [Parameter(Mandatory = $true, Position = 1)][string]$Phieu,
  [string]$Runner = '',
  [string]$Root,
  [switch]$DryRun,
  [int]$TimeoutMinutes = 30,
  [int]$MaxTurns = 40,
  [double]$MaxBudgetUsd = 0
)
$ErrorActionPreference = 'Stop'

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
function Read-Utf8([string]$path) { return [IO.File]::ReadAllText($path, $Utf8NoBom) }
function Fail([string]$msg, [int]$code = 1) { Write-Host ''; Write-Host $msg -ForegroundColor Red; exit $code }
function Quote-Arg([string]$a) {
  if ($a.Length -eq 0) { return '""' }
  if ($a -match '[\s"()*&|<>^%]') { return '"' + $a.Replace('"', '\"') + '"' }
  return $a
}

# --- 1. Thành viên và runner --------------------------------------------------
$teamPath = Join-Path $Root '.cursor/team.json'
if (-not (Test-Path -LiteralPath $teamPath)) { Fail "Thiếu $teamPath" }
$team = (Read-Utf8 $teamPath) | ConvertFrom-Json
$member = $null
foreach ($m in @($team.members)) {
  $a = [string](Get-Prop $m 'agent' (Get-Prop $m 'id' ''))
  if ($a -ieq $Id -or ([string](Get-Prop $m 'id' '')) -ieq $Id) { $member = $m; break }
}
if ($null -eq $member) {
  $ids = (@($team.members) | ForEach-Object { [string](Get-Prop $_ 'agent' (Get-Prop $_ 'id' '')) }) -join ', '
  Fail "Không có thành viên '$Id' trong team.json. Mã hợp lệ: $ids"
}
$agent = [string](Get-Prop $member 'agent' (Get-Prop $member 'id' ''))
$name  = [string](Get-Prop $member 'name' $agent)
$role  = [string](Get-Prop $member 'role' '')
$ro    = [bool](Get-Prop $member 'readonly' $false)
$runnerUse = $Runner
if (-not $runnerUse) { $runnerUse = [string](Get-Prop $member 'runner' 'cursor') }
$runnerUse = $runnerUse.ToLower()
if (@('claude', 'antigravity', 'cursor') -notcontains $runnerUse) { Fail "Runner '$runnerUse' không hợp lệ (claude | antigravity | cursor)." }
$modelMap = Get-Prop $member 'tools' $null
$modelUse = [string](Get-Prop $modelMap $runnerUse 'inherit')
$dispatch = Get-Prop $member 'dispatch' $null
$extraAllow = @(Get-Prop $dispatch 'allowedTools' @())
$extraDeny  = @(Get-Prop $dispatch 'denyEdit' @())

# --- 2. Phiếu -----------------------------------------------------------------
$phieuFull = $Phieu
if (-not [IO.Path]::IsPathRooted($phieuFull)) {
  if (Test-Path -LiteralPath $phieuFull) { $phieuFull = (Resolve-Path -LiteralPath $phieuFull).Path }
  else { $phieuFull = Join-Path $Root $Phieu }
}
if (-not (Test-Path -LiteralPath $phieuFull)) { Fail "Không thấy phiếu: $Phieu" }
$phieuFull = (Resolve-Path -LiteralPath $phieuFull).Path
$rootPrefix = $Root.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
if (-not $phieuFull.StartsWith($rootPrefix, [StringComparison]::OrdinalIgnoreCase)) { Fail "Phiếu phải nằm trong thư mục dự án ($Root)." }
$phieuRel = $phieuFull.Substring($rootPrefix.Length).Replace('\', '/')
if ($phieuRel -notmatch '^[A-Za-z0-9_./-]+$') { Fail "Đường dẫn phiếu '$phieuRel' có ký tự có dấu hoặc ký tự đặc biệt. Hãy đặt tên phiếu bằng chữ không dấu, không khoảng trắng (vd 00_quan-ly/giao-viec/20261215-01-hung.md)." }
$phieuRaw = Read-Utf8 $phieuFull
function Get-Field([string]$raw, [string]$label) {
  $mm = [regex]::Match($raw, '(?m)^\|\s*' + [regex]::Escape($label) + '\s*\|\s*(.*?)\s*\|\s*$')
  if ($mm.Success) { return $mm.Groups[1].Value.Trim() }
  return ''
}
$ma       = Get-Field $phieuRaw 'Mã'
$nguoiNhan = Get-Field $phieuRaw 'Người nhận'
# Mức phức tạp của phiếu (QĐ-053, QUY-TRINH-PO.md §3.8): chấp nhận dạng 'M2 — lý do'; chỉ dùng để nhắc runner.
$mucRaw = Get-Field $phieuRaw 'Mức'
$muc = ''
if ($mucRaw -match '^\s*[Mm]([0-4])(?![0-9])') { $muc = 'M' + $Matches[1] }
if (-not $ma) { $ma = [IO.Path]::GetFileNameWithoutExtension($phieuFull) }
if ($nguoiNhan -and ($nguoiNhan -inotlike "*$name*") -and ($nguoiNhan -inotlike "*$agent*")) {
  Write-Warning "Phiếu ghi người nhận '$nguoiNhan' nhưng bạn đang giao cho '$name' ($agent)."
}
$ketquaFull = [IO.Path]::ChangeExtension($phieuFull, $null).TrimEnd('.') + '.ketqua.md'
$ketquaRel  = $ketquaFull.Substring($rootPrefix.Length).Replace('\', '/')

# --- 3. Lệnh ------------------------------------------------------------------
$defRel = '.claude/agents/' + $agent + '.md'
if ($runnerUse -eq 'antigravity') { $defRel = '.agents/agents/' + $agent + '.md' }
if ($runnerUse -eq 'cursor')      { $defRel = '.cursor/agents/' + $agent + '.md' }
$prompt = "You are team member '" + $agent + "' of the C++17 software project ccplatform (read AGENTS.md first). Follow your agent definition in " + $defRel + ". " +
          "Read the task ticket at " + $phieuRel + " (UTF-8 Vietnamese text) and carry it out. Do not edit the ticket file itself. Do not write 00_quan-ly/nhat-ky.md (the team no longer keeps that journal; git log is the journal). " +
          $(if ($muc) { "This ticket's complexity level is " + $muc + " (QUY-TRINH-PO.md section 3.8): do the work at exactly that level; do not add an LLD, review rounds or test runs beyond it. " } else { "The ticket states no complexity level: do exactly what the ticket asks; do not add an LLD, review rounds or test runs beyond it. " }) +
          "Write results only to the files that the ticket lists as result files" + $(if ($ro) { " (you are read-only: write no files, return the full report in your reply)" } else { "" }) + ". " +
          "Work directly on the main branch (PO decision QD-030): do not create or switch branches, do not merge, do not use git worktrees. Never push, never add remotes, never rewrite git history, never edit thirdparty/. Run tests only inside WSL; test, asan and tsan may run at the same time, but if someone else may be running tests set your own CCTEST_PORT_BASE at least 1000 away (e.g. make -C tests test CCTEST_PORT_BASE=24000), never run two builds of the same configuration in one checkout, and never more than one demo_server/demo_client pair (fixed ports 3388/3399). Reply in Vietnamese using the report format defined in 00_quan-ly/doi-ngu/_chung.md."

$exeName = 'claude'
$installMsg = ''
$argv = @()
switch ($runnerUse) {
  'claude' {
    $exeName = 'claude'
    $deny = @('Edit(./thirdparty/**)', 'Edit(./docs/ARCHITECTURE.md)', 'Edit(./docs/DESIGN-*.md)', 'Edit(./.git/**)', 'Edit(./00_quan-ly/doi-ngu/**)', 'Edit(./00_quan-ly/scripts/**)', 'Edit(./.cursor/**)', 'Edit(./.claude/**)', 'Edit(./.agents/**)', 'Bash(git push:*)', 'Bash(git remote:*)', 'Bash(git rebase:*)', 'Bash(git reset:*)', 'Bash(git filter-branch:*)', 'Bash(git merge:*)', 'Bash(git switch:*)', 'Bash(git checkout:*)', 'Bash(git branch -m:*)', 'Bash(git worktree:*)')
    foreach ($d in $extraDeny) { $deny += ('Edit(./' + ([string]$d).Trim('/', '\') + '/**)') }
    $allow = @('Read', 'Grep', 'Glob')
    if (-not $ro) { $allow += @('Edit', 'Write') }
    foreach ($x in $extraAllow) { $allow += [string]$x }
    $mode = 'acceptEdits'
    if ($ro) { $mode = 'dontAsk' }
    $argv = @('-p', $prompt, '--agent', $agent, '--output-format', 'json', '--max-turns', [string]$MaxTurns, '--permission-mode', $mode, '--allowedTools', ($allow -join ','))
    if ($MaxBudgetUsd -gt 0) { $argv += @('--max-budget-usd', $MaxBudgetUsd.ToString($inv)) }
    $argv += '--disallowedTools'
    $argv += $deny
    $installMsg = 'Không tìm thấy lệnh "claude" (Claude Code).' + $LF + '  Cài bằng PowerShell:  irm https://claude.ai/install.ps1 | iex' + $LF + '  hoặc:                 winget install Anthropic.ClaudeCode' + $LF + '  Tài liệu: https://code.claude.com/docs/en/setup' + $LF + '  Sau khi cài, mở terminal mới, chạy "claude" một lần để đăng nhập hoặc nhập API key của công ty.'
  }
  'antigravity' {
    $exeName = 'agy'
    $argv = @('-p', $prompt, '--agent', $agent, '--output-format', 'json', '--print-timeout', ([string]$TimeoutMinutes + 'm'))
    if (-not $ro) { $argv += @('--mode', 'accept-edits') }
    $installMsg = 'Không tìm thấy lệnh "agy" (Antigravity CLI).' + $LF + '  Cài bằng PowerShell:  irm https://antigravity.google/cli/install.ps1 | iex' + $LF + '  Tài liệu: https://antigravity.google/docs/cli' + $LF + '  Sau khi cài, mở terminal mới, chạy "agy" một lần để đăng nhập (chế độ không tương tác dùng thông tin đã lưu).'
  }
  'cursor' {
    $exeName = 'cursor-agent'
    $argv = @('-p', $prompt)
    if (-not $ro) { $argv += '--force' }
    $installMsg = 'Không tìm thấy lệnh "cursor-agent" (Cursor CLI).' + $LF + '  Cài bằng PowerShell:  irm "https://cursor.com/install?win32=true" | iex' + $LF + '  Tài liệu: https://cursor.com/docs/cli/reference/parameters' + $LF + '  Sau khi cài: cursor-agent login'
  }
}
$exePath = $null
$cmd = Get-Command $exeName -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $cmd -and $runnerUse -eq 'cursor') {
  $exeName = 'agent'
  $cmd = Get-Command 'agent' -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
}
if ($cmd) { $exePath = $cmd.Source }
$shown = $exeName + ' ' + (($argv | ForEach-Object { Quote-Arg ([string]$_) }) -join ' ')

Write-Host ('Giao việc : ' + $ma + ' -> ' + $name + ' (' + $role + ', agent ' + $agent + ')')
Write-Host ('Công cụ   : ' + $runnerUse + '   model: ' + $modelUse + '   chỉ đọc: ' + $ro)
Write-Host ('Phiếu     : ' + $phieuRel)
Write-Host ('Lệnh      : ' + $shown)
if ($runnerUse -eq 'cursor') { Write-Warning 'Cú pháp chạy không tương tác của Cursor CLI chưa được xác minh với tài liệu Cursor hiện hành; vai được chọn bằng lời nhắc (không có cờ chọn subagent). Nếu lỗi, đổi -Runner claude hoặc antigravity.' }
if (-not $exePath) {
  Write-Host ''
  Write-Host $installMsg -ForegroundColor Yellow
  if ($DryRun) { Write-Host ''; Write-Host '[DRY] Chưa cài CLI nên chỉ in lệnh; không chạy gì.'; exit 0 }
  exit 2
}
if ($DryRun) { Write-Host ''; Write-Host '[DRY] Không chạy lệnh, không ghi file.'; exit 0 }

# --- 4. Trạng thái phiếu, chạy, ghi kết quả -----------------------------------
function Set-PhieuStatus([string]$value) {
  $raw = Read-Utf8 $phieuFull
  $rx = New-Object System.Text.RegularExpressions.Regex('(?m)^(\|\s*Trạng thái\s*\|\s*)(.*?)(\s*\|\s*)$')
  $mm = $rx.Match($raw)
  if (-not $mm.Success) { Write-Warning 'Phiếu không có dòng "| Trạng thái | ... |" nên không cập nhật được trạng thái.'; return }
  $g = $mm.Groups[2]
  $new = $raw.Substring(0, $g.Index) + $value + $raw.Substring($g.Index + $g.Length)
  [IO.File]::WriteAllText($phieuFull, $new, $Utf8NoBom)
}
function Get-DirSig([string[]]$dirs) {
  $sig = @()
  foreach ($d in $dirs) {
    if (-not (Test-Path -LiteralPath $d)) { $sig += ($d + ':none'); continue }
    $files = @(Get-ChildItem -LiteralPath $d -Recurse -File -Force -ErrorAction SilentlyContinue)
    $len = 0; $ticks = 0
    foreach ($f in $files) { $len += $f.Length; if ($f.LastWriteTimeUtc.Ticks -gt $ticks) { $ticks = $f.LastWriteTimeUtc.Ticks } }
    $sig += ($d + ':' + $files.Count + ':' + $len + ':' + $ticks)
  }
  return ($sig -join '|')
}
$protected = @((Join-Path $Root 'thirdparty'))
$sigBefore = Get-DirSig $protected

Set-PhieuStatus 'đang làm'
Write-Host ''
Write-Host ('Đang chạy... (có thể mất vài phút; tối đa ' + $TimeoutMinutes + ' phút)')
$started = Get-Date

$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $exePath
$psi.Arguments = (($argv | ForEach-Object { Quote-Arg ([string]$_) }) -join ' ')
$psi.WorkingDirectory = $Root
$psi.UseShellExecute = $false
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError = $true
$psi.RedirectStandardInput = $true
$psi.CreateNoWindow = $true
$psi.StandardOutputEncoding = $Utf8NoBom
$psi.StandardErrorEncoding = $Utf8NoBom
$timedOut = $false
$stdout = ''; $stderr = ''; $exit = -1
try {
  $p = [System.Diagnostics.Process]::Start($psi)
  $p.StandardInput.Close()
  $tOut = $p.StandardOutput.ReadToEndAsync()
  $tErr = $p.StandardError.ReadToEndAsync()
  if (-not $p.WaitForExit($TimeoutMinutes * 60 * 1000)) {
    $timedOut = $true
    try { $p.Kill() } catch { }
  }
  $p.WaitForExit()
  $stdout = $tOut.Result; $stderr = $tErr.Result; $exit = $p.ExitCode
} catch {
  $stderr = $_.Exception.Message
}
$secs = [math]::Round(((Get-Date) - $started).TotalSeconds, 1)

# Phân tích đầu ra JSON của claude / agy
$response = $stdout.Trim()
$okRun = ($exit -eq 0 -and -not $timedOut)
$meta = @()
if ($runnerUse -ne 'cursor') {
  $json = $null
  try { $json = $stdout | ConvertFrom-Json } catch { $json = $null }
  if ($null -ne $json) {
    if ($runnerUse -eq 'claude') {
      $r = Get-Prop $json 'result' $null
      if ($null -ne $r) { $response = [string]$r }
      if ([bool](Get-Prop $json 'is_error' $false)) { $okRun = $false }
      $sid = Get-Prop $json 'session_id' ''; if ($sid) { $meta += ('session_id: ' + $sid) }
      $nt = Get-Prop $json 'num_turns' $null; if ($null -ne $nt) { $meta += ('số lượt: ' + $nt) }
      $cost = Get-Prop $json 'total_cost_usd' $null; if ($null -ne $cost) { $meta += ('chi phí ước tính (USD): ' + $cost) }
    } else {
      $r = Get-Prop $json 'response' $null
      if ($null -ne $r) { $response = [string]$r }
      $st = [string](Get-Prop $json 'status' '')
      if ($st -and $st -ne 'SUCCESS') { $okRun = $false; $err = Get-Prop $json 'error' ''; if ($err) { $response = 'LỖI (' + $st + '): ' + $err + $LF + $LF + $response } }
      $cid = Get-Prop $json 'conversation_id' ''; if ($cid) { $meta += ('conversation_id: ' + $cid) }
      $nt = Get-Prop $json 'num_turns' $null; if ($null -ne $nt) { $meta += ('số lượt: ' + $nt) }
    }
  }
}
if ($timedOut) { $response = 'QUÁ THỜI GIAN (' + $TimeoutMinutes + ' phút), đã dừng tiến trình.' + $LF + $LF + $response }
if (-not $okRun -and $stderr.Trim()) { $response += $LF + $LF + 'stderr:' + $LF + $BT + $BT + $BT + $LF + $stderr.Trim() + $LF + $BT + $BT + $BT }

$sigAfter = Get-DirSig $protected
$changed = ($sigBefore -ne $sigAfter)
$final = 'đã trả kết quả'
if (-not $okRun) { $final = 'lỗi' }
$stamp = $started.ToString('yyyy-MM-dd HH:mm:ss', $inv)

$sec = New-Object System.Text.StringBuilder
[void]$sec.Append('## Lần chạy ' + $stamp + ' — ' + $name + ' (' + $agent + ') — ' + $runnerUse + ' — ' + $final + $LF + $LF)
[void]$sec.Append('- Model cấu hình: ' + $modelUse + ' ; chỉ đọc: ' + $ro + $LF)
[void]$sec.Append('- Thời lượng: ' + $secs + ' giây ; mã thoát: ' + $exit + $LF)
foreach ($x in $meta) { [void]$sec.Append('- ' + $x + $LF) }
if ($changed) { [void]$sec.Append('- **CẢNH BÁO: thirdparty/ đã thay đổi trong lúc chạy. Kiểm tra ngay bằng git diff và khôi phục.**' + $LF) }
[void]$sec.Append($LF + '### Phản hồi' + $LF + $LF + $response.Trim() + $LF + $LF)

$head = ''
if (-not (Test-Path -LiteralPath $ketquaFull)) { $head = '# Kết quả giao việc — ' + $ma + $LF + $LF + '(File này do giao-viec.ps1 ghi nối tiếp; phiếu gốc: ' + $BT + $phieuRel + $BT + ')' + $LF + $LF }
$old = ''
if (Test-Path -LiteralPath $ketquaFull) { $old = Read-Utf8 $ketquaFull }
[IO.File]::WriteAllText($ketquaFull, $old + $head + $sec.ToString(), $Utf8NoBom)
Set-PhieuStatus $final

# Không ghi 00_quan-ly/nhat-ky.md nữa (Lang 24/12/2026, QĐ-051): ketqua và trạng thái phiếu là đủ, git log là nhật ký.

Write-Host ''
Write-Host ('Trạng thái : ' + $final + '   (' + $secs + ' giây, mã thoát ' + $exit + ')')
Write-Host ('Kết quả    : ' + $ketquaRel)
if ($changed) { Write-Host 'CẢNH BÁO: thirdparty/ đã thay đổi trong lúc chạy. Kiểm tra ngay bằng git diff.' -ForegroundColor Red }
if ($okRun) { exit 0 } else { exit 1 }
