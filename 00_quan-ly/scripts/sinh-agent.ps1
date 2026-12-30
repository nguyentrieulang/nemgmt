<#
.SYNOPSIS
  Sinh file agent cho Cursor, Claude Code và Antigravity từ một nguồn duy nhất.
.DESCRIPTION
  Đọc .cursor/team.json và 00_quan-ly/doi-ngu/<agent>.md (+ _chung.md), rồi ghi:
    .cursor/agents/<id>.md   (Cursor:      name, description, model, readonly)
    .claude/agents/<id>.md   (Claude Code: name, description, model, tools nếu chỉ đọc)
    .agents/agents/<id>.md   (Antigravity: name, description, model, subagent, mainAgent, tools nếu chỉ đọc)
    CLAUDE.md và GEMINI.md   ở thư mục gốc (trỏ về AGENTS.md và quy tắc chung)
    .claude/commands/<lệnh>.md và .agents/skills/<lệnh>/SKILL.md   sinh từ .cursor/commands/<lệnh>.md (nguồn duy nhất cho các lệnh /yeu-cau, /po-chot, /tien-do, /giao-viec, /lap-phieu;
      /lap-phieu trong Claude Code có model: opus; Antigravity đọc lệnh dưới dạng skill theo chuẩn SKILL.md, CHƯA kiểm chứng việc gọi bằng /<tên> trên máy này)
  Chạy lại nhiều lần cho kết quả giống nhau (idempotent): file không đổi thì không ghi lại.
  File sinh ra có dòng chú thích "FILE SINH TỰ ĐỘNG"; file cùng tên không có dòng này (do bạn viết tay) sẽ KHÔNG bị ghi đè
  trừ khi dùng -Force. Đầu ra là UTF-8 không BOM, xuống dòng LF. Tương thích Windows PowerShell 5.1.

  Lưu ý Cursor: Cursor cũng đọc .claude/agents, nhưng khi trùng tên thì .cursor/agents được ưu tiên. Vì script luôn
  sinh cả hai bộ cùng tên, Cursor dùng file .cursor/agents (model theo ID Cursor), không bị lệch với alias của Claude Code.
  Đừng xóa riêng .cursor/agents mà giữ .claude/agents: khi đó Cursor sẽ đọc file Claude với model "opus"/"sonnet" không phải ID của Cursor.
.PARAMETER Root
  Thư mục gốc dự án. Mặc định: hai cấp trên thư mục script.
.PARAMETER Tool
  all (mặc định) | cursor | claude | antigravity
.PARAMETER DryRun
  Chỉ in những gì sẽ ghi, không ghi file.
.PARAMETER Clean
  Xóa file agent sinh tự động (có dòng chú thích) không còn thành viên tương ứng trong team.json.
.PARAMETER Force
  Cho phép ghi đè file cùng tên không phải do script sinh ra.
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\sinh-agent.ps1
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File 00_quan-ly\scripts\sinh-agent.ps1 -DryRun
#>
[CmdletBinding()]
param(
  [string]$Root,
  [ValidateSet('all','cursor','claude','antigravity')][string]$Tool = 'all',
  [switch]$DryRun,
  [switch]$Clean,
  [switch]$Force
)
$ErrorActionPreference = 'Stop'

if (-not $Root) { $Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot) }
$Root = (Resolve-Path -LiteralPath $Root).Path

$Utf8NoBom = New-Object System.Text.UTF8Encoding($false)
$Marker    = 'FILE SINH TỰ ĐỘNG'
$LF        = [string][char]10
$CR        = [string][char]13

function Get-Prop($obj, [string]$name, $default = $null) {
  if ($null -eq $obj) { return $default }
  $p = $obj.PSObject.Properties[$name]
  if ($null -eq $p -or $null -eq $p.Value) { return $default }
  return $p.Value
}
function Read-Utf8([string]$path) { return [IO.File]::ReadAllText($path, $Utf8NoBom) }
function ConvertTo-Lf([string]$s) { return $s.Replace($CR + $LF, $LF).Replace($CR, $LF) }
function ConvertTo-YamlString([string]$s) {
  $t = ($s -replace '\s*[\r\n]+\s*', ' ').Replace('\', '\\').Replace('"', '\"')
  return '"' + $t + '"'
}
function ConvertTo-YamlScalar([string]$s) {
  if ($s -match '^[A-Za-z0-9._\-\[\]=,]+$') { return $s }
  return (ConvertTo-YamlString $s)
}
$script:stat = @{ moi = 0; capnhat = 0; khongdoi = 0; boqua = 0; xoa = 0 }
function Write-Generated([string]$path, [string]$content) {
  $content = (ConvertTo-Lf $content).TrimEnd($LF) + $LF
  $rel = $path.Substring($Root.Length).TrimStart('\', '/')
  if (Test-Path -LiteralPath $path) {
    $old = ConvertTo-Lf (Read-Utf8 $path)
    if ($old -eq $content) { $script:stat.khongdoi++; return }
    if (($old -notlike "*$Marker*") -and -not $Force) {
      Write-Warning "Bỏ qua $rel : file đã có, không phải do sinh-agent.ps1 tạo (dùng -Force để ghi đè)."
      $script:stat.boqua++; return
    }
    if ($DryRun) { Write-Host "[DRY] cập nhật $rel"; $script:stat.capnhat++; return }
    [IO.File]::WriteAllText($path, $content, $Utf8NoBom)
    Write-Host "cập nhật  $rel"; $script:stat.capnhat++
  } else {
    if ($DryRun) { Write-Host "[DRY] tạo mới $rel"; $script:stat.moi++; return }
    $dir = Split-Path -Parent $path
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
    [IO.File]::WriteAllText($path, $content, $Utf8NoBom)
    Write-Host "tạo mới   $rel"; $script:stat.moi++
  }
}

# --- Đọc nguồn ---------------------------------------------------------------
$teamPath  = Join-Path $Root '.cursor/team.json'
$doiNguDir = Join-Path $Root '00_quan-ly/doi-ngu'
if (-not (Test-Path -LiteralPath $teamPath))  { throw "Thiếu $teamPath" }
if (-not (Test-Path -LiteralPath $doiNguDir)) { throw "Thiếu thư mục $doiNguDir" }
$team = (Read-Utf8 $teamPath) | ConvertFrom-Json
$members = @($team.members)
if ($members.Count -eq 0) { throw "team.json không có thành viên." }

$chungPath = Join-Path $doiNguDir '_chung.md'
$chung = ''
if (Test-Path -LiteralPath $chungPath) { $chung = (ConvertTo-Lf (Read-Utf8 $chungPath)).Trim() }
else { Write-Warning "Không có _chung.md; agent sẽ không có phần quy tắc chung." }

$claudeOk = @('opus', 'sonnet', 'haiku', 'fable', 'inherit')
$agyOk    = @('inherit', 'flash', 'pro')

$errors = New-Object System.Collections.ArrayList
$items  = New-Object System.Collections.ArrayList
$seen   = @{}
foreach ($m in $members) {
  $id    = [string](Get-Prop $m 'id' '')
  $agent = [string](Get-Prop $m 'agent' $id)
  if ($agent -notmatch '^[a-z][a-z0-9-]*$') { [void]$errors.Add("Thành viên '$id': agent '$agent' phải là chữ thường ASCII (a-z, 0-9, gạch nối)."); continue }
  if ($seen.ContainsKey($agent)) { [void]$errors.Add("Trùng tên agent '$agent'."); continue }
  $seen[$agent] = $true
  $src = Join-Path $doiNguDir ($agent + '.md')
  if (-not (Test-Path -LiteralPath $src)) { [void]$errors.Add("Thiếu 00_quan-ly/doi-ngu/$agent.md"); continue }
  $tools = Get-Prop $m 'tools' $null
  $mCursor = [string](Get-Prop $tools 'cursor' 'inherit')
  $mClaude = [string](Get-Prop $tools 'claude' 'inherit')
  $mAgy    = [string](Get-Prop $tools 'antigravity' 'inherit')
  if ([string]::IsNullOrWhiteSpace($mCursor)) { [void]$errors.Add("$agent : tools.cursor rỗng"); continue }
  if (($claudeOk -notcontains $mClaude) -and ($mClaude -notmatch '^claude-[a-z0-9.\-]+$')) { [void]$errors.Add("$agent : tools.claude='$mClaude' không hợp lệ (opus|sonnet|haiku|fable|inherit hoặc ID đầy đủ claude-...)."); continue }
  if ($agyOk -notcontains $mAgy) { [void]$errors.Add("$agent : tools.antigravity='$mAgy' không hợp lệ (inherit|flash|pro)."); continue }
  $name  = [string](Get-Prop $m 'name' $agent)
  $role  = [string](Get-Prop $m 'role' '')
  $call  = ([string](Get-Prop $m 'call' ($name + ' ơi, '))).Trim().TrimEnd(',').Trim()
  $sum   = ([string](Get-Prop $m 'summary' '')).Trim()
  $scope = ([string](Get-Prop $m 'scope' '')).Trim()
  $desc  = $name + ' — ' + $role + '.'
  if ($sum) { $desc += ' ' + $sum.TrimEnd('.') + '.' }
  $desc += ' Dùng khi Lang gọi "' + $call + '"'
  if ($scope) { $desc += ' hoặc khi việc thuộc phạm vi: ' + $scope.TrimEnd('.') + '.' } else { $desc += '.' }
  $ro = [bool](Get-Prop $m 'readonly' $false)
  $body = (ConvertTo-Lf (Read-Utf8 $src)).Trim()
  if ($chung) { $body += $LF + $LF + '---' + $LF + $LF + $chung }
  $tl = Get-Prop $m 'toolList' $null
  [void]$items.Add([pscustomobject]@{
    Agent = $agent; Name = $name; Role = $role; Call = $call; Desc = $desc; Ro = $ro; Body = $body
    Cursor = $mCursor; Claude = $mClaude; Agy = $mAgy
    ClaudeTools = @(Get-Prop $tl 'claude' @('Read', 'Grep', 'Glob'))
    AgyTools    = @(Get-Prop $tl 'antigravity' @('read_file', 'send_message'))
  })
}
if ($errors.Count -gt 0) { throw ('Lỗi cấu hình:' + $LF + '  ' + ($errors -join ($LF + '  '))) }

$doCursor = ($Tool -eq 'all' -or $Tool -eq 'cursor')
$doClaude = ($Tool -eq 'all' -or $Tool -eq 'claude')
$doAgy    = ($Tool -eq 'all' -or $Tool -eq 'antigravity')

function Get-Header([string]$agent) {
  return '<!-- ' + $Marker + ' bởi 00_quan-ly/scripts/sinh-agent.ps1 từ .cursor/team.json và 00_quan-ly/doi-ngu/' + $agent + '.md. ĐỪNG SỬA TRỰC TIẾP: sửa nguồn rồi chạy lại script. -->'
}
function Join-Doc([string[]]$front, [string]$hdr, [string]$body) {
  return ($front -join $LF) + $LF + $LF + $hdr + $LF + $LF + $body
}

# --- Sinh từng agent ---------------------------------------------------------
foreach ($it in $items) {
  $hdr = Get-Header $it.Agent
  if ($doCursor) {
    $fm = @('---', ('name: ' + $it.Agent), ('description: ' + (ConvertTo-YamlString $it.Desc)), ('model: ' + (ConvertTo-YamlScalar $it.Cursor)), ('readonly: ' + $it.Ro.ToString().ToLower()), '---')
    Write-Generated (Join-Path $Root ('.cursor/agents/' + $it.Agent + '.md')) (Join-Doc $fm $hdr $it.Body)
  }
  if ($doClaude) {
    $fm = @('---', ('name: ' + $it.Agent), ('description: ' + (ConvertTo-YamlString $it.Desc)), ('model: ' + (ConvertTo-YamlScalar $it.Claude)))
    if ($it.Ro) { $fm += ('tools: ' + ($it.ClaudeTools -join ', ')) }
    $fm += '---'
    Write-Generated (Join-Path $Root ('.claude/agents/' + $it.Agent + '.md')) (Join-Doc $fm $hdr $it.Body)
  }
  if ($doAgy) {
    $fm = @('---', ('name: ' + $it.Agent), ('description: ' + (ConvertTo-YamlString $it.Desc)), ('model: ' + (ConvertTo-YamlScalar $it.Agy)), 'subagent: true', 'mainAgent: true')
    if ($it.Ro) { $fm += 'tools:'; foreach ($t in $it.AgyTools) { $fm += ('  - ' + $t) } }
    $fm += '---'
    Write-Generated (Join-Path $Root ('.agents/agents/' + $it.Agent + '.md')) (Join-Doc $fm $hdr $it.Body)
  }
}

# --- Lệnh (slash commands) từ .cursor/commands ---------------------------------
# Nguồn duy nhất: .cursor/commands/*.md. Sinh bản cho Claude Code (.claude/commands) và Antigravity (.agents/skills/<tên>/SKILL.md).
$cmdSrcDir = Join-Path $Root '.cursor/commands'
$claudeCmdExtra = @{ 'lap-phieu' = @('model: opus', 'argument-hint: "<yêu cầu của Lang>"') }
if ((Test-Path -LiteralPath $cmdSrcDir) -and ($doClaude -or $doAgy)) {
  foreach ($cf in @(Get-ChildItem -LiteralPath $cmdSrcDir -Filter '*.md' -File)) {
    $cname = [IO.Path]::GetFileNameWithoutExtension($cf.Name)
    if ($cname -notmatch '^[a-z][a-z0-9-]*$') { continue }
    $craw = ConvertTo-Lf (Read-Utf8 $cf.FullName)
    $cdesc = ''; $cbody = $craw.Trim()
    $cm = [regex]::Match($craw, '(?s)\A---\n(.*?)\n---\n(.*)\z')
    if ($cm.Success) {
      $cbody = $cm.Groups[2].Value.Trim()
      $dm = [regex]::Match($cm.Groups[1].Value, '(?m)^description:\s*(.*)$')
      if ($dm.Success) { $cdesc = $dm.Groups[1].Value.Trim() }
    }
    $chdr = '<!-- ' + $Marker + ' bởi 00_quan-ly/scripts/sinh-agent.ps1 từ .cursor/commands/' + $cf.Name + '. ĐỪNG SỬA TRỰC TIẾP: sửa file nguồn rồi chạy lại script. -->'
    if ($doClaude) {
      $fm = @('---', ('description: ' + (ConvertTo-YamlString $cdesc)))
      if ($claudeCmdExtra.ContainsKey($cname)) { $fm += $claudeCmdExtra[$cname] }
      $fm += '---'
      Write-Generated (Join-Path $Root ('.claude/commands/' + $cname + '.md')) (Join-Doc $fm $chdr $cbody)
    }
    if ($doAgy) {
      $fm = @('---', ('name: ' + $cname), ('description: ' + (ConvertTo-YamlString $cdesc)), '---')
      Write-Generated (Join-Path $Root ('.agents/skills/' + $cname + '/SKILL.md')) (Join-Doc $fm $chdr $cbody)
    }
  }
}

# --- CLAUDE.md và GEMINI.md --------------------------------------------------
$rows = @('| Lang gọi | Agent | Vai trò |', '|---|---|---|')
foreach ($it in $items) { $rows += ('| ' + $it.Call + ' | ' + $it.Agent + ' | ' + $it.Role + ' |') }
$tableText = $rows -join $LF
$hdrRoot = '<!-- ' + $Marker + ' bởi 00_quan-ly/scripts/sinh-agent.ps1. ĐỪNG SỬA TRỰC TIẾP: sửa script/nguồn rồi chạy lại. -->'
$nMem = [string]$items.Count

if ($doClaude) {
  $c = @(
    $hdrRoot, '',
    '# CLAUDE.md — repo ccplatform (C++17)', '',
    '@AGENTS.md',
    '@00_quan-ly/doi-ngu/_chung.md',
    '@00_quan-ly/QUY-TRINH-PO.md', '',
    '## Claude Code trong repo này', '',
    '- Dự án phần mềm C++17 (Linux/pthread). Trả lời bằng tiếng Việt; code và comment tiếng Anh. Build/test chạy trong WSL; `test`, `asan`, `tsan` chạy cùng lúc được, người hoặc checkout thứ hai trên cùng máy đặt `CCTEST_PORT_BASE` riêng (`AGENTS.md` §2).',
    ('- Đội ngũ gồm ' + $nMem + ' subagent trong `.claude/agents/`. Khi Lang gọi tên ở đầu câu, dùng đúng subagent tương ứng:'), '',
    $tableText, '',
    '- Nếu phiên này đã chạy dưới một vai cụ thể (`claude --agent <id>` hoặc subagent), giữ đúng vai đó. Nếu không có vai nào: bạn là **Quân** (chủ trì), Lang là Product Owner. Đọc `00_quan-ly/doi-ngu/quan.md` và `00_quan-ly/QUY-TRINH-PO.md` rồi làm theo; chỉ hỏi Lang ở các cổng PO qua `00_quan-ly/CAN-PO-CHOT.md`.',
    '- Các lệnh `/yeu-cau`, `/po-chot`, `/tien-do`, `/giao-viec` nằm ở `.cursor/commands/<lệnh>.md` (Cursor chạy trực tiếp). Với Claude Code: đọc file lệnh tương ứng và làm theo.',
    '- Không push, không thêm remote, không viết lại lịch sử; làm và commit thẳng trên `main`, không tách nhánh `feature/*`, không merge (Lang 18/12/2026, QĐ-030; `QUY-TRINH-PO.md` §3.7). Mỗi việc một commit nhỏ, cây làm việc sạch trước khi bắt đầu việc mới; thân commit bắt buộc có `Task:` (mã việc và nhiệm vụ commit hoàn thành), `Changes:` (code | docs | process), `Status:`, `Verify:`, dòng cuối `Agent: <mã>` (Lang 23/12/2026, QĐ-040; khuôn ở `AGENTS.md` §4). Không sửa `thirdparty/`. Không đọc file khóa/bí mật.'
  ) -join $LF
  Write-Generated (Join-Path $Root 'CLAUDE.md') $c
}
if ($doAgy) {
  $g = @(
    $hdrRoot, '',
    '# GEMINI.md — repo ccplatform (C++17)', '',
    'Antigravity tự nạp `AGENTS.md` ở cùng thư mục (bối cảnh repo, build/test WSL, quy ước code, git, đội ngũ).', '',
    '@[Quy tắc chung](00_quan-ly/doi-ngu/_chung.md)',
    '@[Quy trình Product Owner](00_quan-ly/QUY-TRINH-PO.md)', '',
    '## Antigravity trong repo này', '',
    '- Dự án phần mềm C++17 (Linux/pthread). Trả lời bằng tiếng Việt; code và comment tiếng Anh. Build/test chạy trong WSL; `test`, `asan`, `tsan` chạy cùng lúc được, người hoặc checkout thứ hai trên cùng máy đặt `CCTEST_PORT_BASE` riêng (`AGENTS.md` §2).',
    ('- Đội ngũ gồm ' + $nMem + ' agent trong `.agents/agents/` (dùng làm agent chính hoặc subagent). Khi Lang gọi tên ở đầu câu, dùng agent tương ứng:'), '',
    $tableText, '',
    '- Nếu phiên này chạy dưới một agent cụ thể (`agy --agent <id>`), giữ đúng vai đó. Nếu không: bạn là **Quân** (chủ trì), Lang là Product Owner. Đọc `00_quan-ly/doi-ngu/quan.md` và `00_quan-ly/QUY-TRINH-PO.md`; chỉ hỏi Lang ở các cổng PO qua `00_quan-ly/CAN-PO-CHOT.md`.',
    '- Các lệnh `/yeu-cau`, `/po-chot`, ... nằm ở `.cursor/commands/<lệnh>.md`. Với Antigravity: đọc file lệnh tương ứng và làm theo.',
    '- Không push, không thêm remote, không viết lại lịch sử; làm và commit thẳng trên `main`, không tách nhánh `feature/*`, không merge (Lang 18/12/2026, QĐ-030; `QUY-TRINH-PO.md` §3.7). Mỗi việc một commit nhỏ, cây làm việc sạch trước khi bắt đầu việc mới; thân commit bắt buộc có `Task:` (mã việc và nhiệm vụ commit hoàn thành), `Changes:` (code | docs | process), `Status:`, `Verify:`, dòng cuối `Agent: <mã>` (Lang 23/12/2026, QĐ-040; khuôn ở `AGENTS.md` §4). Không sửa `thirdparty/`. Không đọc file khóa/bí mật.'
  ) -join $LF
  Write-Generated (Join-Path $Root 'GEMINI.md') $g
}

# --- Dọn file mồ côi (tùy chọn) ----------------------------------------------
if ($Clean) {
  $dirs = @()
  if ($doCursor) { $dirs += (Join-Path $Root '.cursor/agents') }
  if ($doClaude) { $dirs += (Join-Path $Root '.claude/agents') }
  if ($doAgy)    { $dirs += (Join-Path $Root '.agents/agents') }
  foreach ($d in $dirs) {
    if (-not (Test-Path -LiteralPath $d)) { continue }
    foreach ($f in @(Get-ChildItem -LiteralPath $d -Filter '*.md' -File)) {
      $base = [IO.Path]::GetFileNameWithoutExtension($f.Name)
      if ($seen.ContainsKey($base)) { continue }
      if ((Read-Utf8 $f.FullName) -notlike "*$Marker*") { continue }
      if ($DryRun) { Write-Host "[DRY] xóa $($f.FullName)" } else { Remove-Item -LiteralPath $f.FullName; Write-Host "xóa       $($f.FullName)" }
      $script:stat.xoa++
    }
  }
}

if ($Tool -ne 'all' -and $Tool -ne 'cursor' -and -not (Test-Path -LiteralPath (Join-Path $Root '.cursor/agents'))) {
  Write-Warning "Chưa có .cursor/agents. Cursor cũng đọc .claude/agents nên sẽ thấy model alias của Claude (opus/sonnet/haiku) mà Cursor không hiểu. Hãy chạy lại với -Tool all."
}
$prefix = ''
if ($DryRun) { $prefix = '[DRY] ' }
Write-Host ($prefix + ('Xong: {0} thành viên. Mới {1}, cập nhật {2}, không đổi {3}, bỏ qua {4}, xóa {5}.' -f $items.Count, $script:stat.moi, $script:stat.capnhat, $script:stat.khongdoi, $script:stat.boqua, $script:stat.xoa))
