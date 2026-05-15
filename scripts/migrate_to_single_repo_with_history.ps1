param(
  [string]$RepoRoot = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win",
  [string]$FrontPath = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\RTSP-Analyzer",
  [string]$BackPath = "D:\WJH\Learn\EasyPlayer\EasyPlayer-RTSP-Win\RTSP-Analyzer - back",
  [string]$FrontBranch = "master",
  [string]$BackBranch = "master"
)

$ErrorActionPreference = "Stop"
Set-Location $RepoRoot

function Ensure-CleanRoot {
  $status = git status --porcelain
  if ($status) {
    throw "Root repository is not clean. Commit or stash changes before migration."
  }
}

function Ensure-Dir([string]$path, [string]$name) {
  if (-not (Test-Path $path)) { throw "$name path not found: $path" }
  if (-not (Test-Path (Join-Path $path ".git"))) { throw "$name is not a git repo: $path" }
}

Ensure-CleanRoot
Ensure-Dir $FrontPath "frontend"
Ensure-Dir $BackPath "backend"

# Add temporary local remotes
$frontRemote = "front_local"
$backRemote = "back_local"

if ((git remote) -contains $frontRemote) { git remote remove $frontRemote }
if ((git remote) -contains $backRemote) { git remote remove $backRemote }

git remote add $frontRemote $FrontPath
git remote add $backRemote $BackPath

git fetch $frontRemote
git fetch $backRemote

# Remove gitlink entries from index
if ((git ls-files --stage RTSP-Analyzer) -match "^160000") {
  git rm --cached RTSP-Analyzer
}
if ((git ls-files --stage "RTSP-Analyzer - back") -match "^160000") {
  git rm --cached "RTSP-Analyzer - back"
}

git commit -m "chore(monorepo): remove gitlinks before subtree import"

# Import full history into prefixes
git subtree add --prefix=RTSP-Analyzer $frontRemote $FrontBranch
git subtree add --prefix="RTSP-Analyzer - back" $backRemote $BackBranch

# Rename nested .git directories (non-destructive)
$frontGit = Join-Path $FrontPath ".git"
$backGit = Join-Path $BackPath ".git"
if (Test-Path $frontGit) {
  Rename-Item $frontGit ".git.subrepo.bak" -Force
}
if (Test-Path $backGit) {
  Rename-Item $backGit ".git.subrepo.bak" -Force
}

# Cleanup temporary remotes
git remote remove $frontRemote
git remote remove $backRemote

Write-Host "Monorepo migration completed."
Write-Host "Validate with: git log --oneline -- RTSP-Analyzer"
Write-Host "Validate with: git log --oneline -- \"RTSP-Analyzer - back\""
