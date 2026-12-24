[CmdletBinding()]
param(
    [string]$ProjectDir = $PSScriptRoot
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Get-Sha256([string]$Path) {
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

if (-not (Test-Path -LiteralPath $ProjectDir -PathType Container)) {
    Write-Host "FAIL: project directory not found: $ProjectDir"
    exit 1
}

$project = (Resolve-Path -LiteralPath $ProjectDir).Path
$x64 = Join-Path $project 'bin\x64\Release\myAkelpad.exe'
$win32 = Join-Path $project 'bin\Win32\Release\myAkelpad.exe'
$rootCopy = Join-Path $project 'myAkelpad.exe'

$errors = New-Object System.Collections.Generic.List[string]

# Latest build input: a release output must not be older than any source.
$newestInput = Get-ChildItem -LiteralPath $project -Recurse -File |
    Where-Object {
        $_.FullName -notmatch '\\(bin|obj|\.vs)\\' -and
        $_.Extension -in '.cpp', '.h', '.rc', '.ico', '.manifest'
    } |
    Sort-Object LastWriteTimeUtc -Descending |
    Select-Object -First 1

$hashes = @{}
foreach ($pair in @(@('x64', $x64), @('win32', $win32))) {
    $name = [string]$pair[0]
    $path = [string]$pair[1]
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        $errors.Add("missing Release build output: $path")
        continue
    }
    $item = Get-Item -LiteralPath $path
    if ($null -ne $newestInput -and $item.LastWriteTimeUtc -lt $newestInput.LastWriteTimeUtc) {
        $errors.Add("stale $name Release build: $path is older than $($newestInput.Name) ($($newestInput.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss')))")
    }
    $hashes[$name] = Get-Sha256 $path
}

if (-not (Test-Path -LiteralPath $rootCopy -PathType Leaf)) {
    $errors.Add("missing root copy: $rootCopy")
}
elseif ($hashes.ContainsKey('x64')) {
    $rootHash = Get-Sha256 $rootCopy
    if ($rootHash -ne $hashes['x64']) {
        $errors.Add("stale root copy: $rootCopy does not match bin\x64\Release\myAkelpad.exe")
    }
}

# Every active copy anywhere in the project must match one of the current
# Release builds. Backups under bin\_old_running_* are historical and ignored.
$copies = Get-ChildItem -LiteralPath $project -Recurse -File -Filter 'myAkelpad.exe' |
    Where-Object { $_.FullName -notmatch '\\bin\\_old_running_[^\\]+\\' }
foreach ($copy in $copies) {
    $copyPath = $copy.FullName
    if ($copyPath -ieq $x64 -or $copyPath -ieq $win32 -or $copyPath -ieq $rootCopy) {
        continue
    }
    $copyHash = Get-Sha256 $copyPath
    $matchesBuild = $false
    foreach ($key in $hashes.Keys) {
        if ($copyHash -eq $hashes[$key]) {
            $matchesBuild = $true
            break
        }
    }
    if (-not $matchesBuild) {
        $errors.Add("stale extra copy: $copyPath does not match any current Release build")
    }
}

if ($errors.Count -gt 0) {
    foreach ($message in $errors) {
        Write-Host "FAIL: $message"
    }
    exit 1
}

Write-Host 'OK: all myAkelpad.exe copies match the current Release builds.'
Write-Host "x64   $($hashes['x64'])  $x64"
Write-Host "win32 $($hashes['win32'])  $win32"
Write-Host "root  $($hashes['x64'])  $rootCopy"
exit 0
