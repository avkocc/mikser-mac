# Mikser – build the Windows setup (Mikser-Windows-Setup.exe) from the plugins you built with build-windows.ps1.
# Run in PowerShell from the repo folder:   powershell -ExecutionPolicy Bypass -File scripts\make-installer-windows.ps1
# Needs NSIS (free). If it is missing, the script installs it with winget.
# Result: dist\Mikser-Windows-Setup.exe  -> upload it to the server into /var/lib/mikser/downloads/
$ErrorActionPreference = "Stop"
Set-Location (Split-Path $PSScriptRoot -Parent)

$version = (Select-String -Path CMakeLists.txt -Pattern 'project\(\w+ VERSION ([0-9.]+)').Matches[0].Groups[1].Value
if (-not $version) { throw "could not read the version from CMakeLists.txt" }

# 1. collect the built plugins
$plugins = "Scrub","ScrubPro","Harun","Smash","Sog","Samt","Funke","Dig","Tap","Platz","Biss","Echo","Zwilling","Glut","Ton","DeEss","Verb","Limit","Shot","Pinsel","Eq","Comp","Multi","Loud","Harmony","Rummelo"
$stage = Join-Path (Get-Location) "build\installer-stage"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
$found = 0
foreach ($t in $plugins) {
  $dir = "build\${t}_artefacts\Release\VST3"
  if (-not (Test-Path $dir)) { Write-Host "missing: $t (run scripts\build-windows.ps1 first)"; continue }
  Get-ChildItem $dir -Filter "Mikser *.vst3" | ForEach-Object {
    Copy-Item -Recurse $_.FullName (Join-Path $stage $_.Name)
    $found++
  }
}
if ($found -eq 0) { throw "no built plugins found. Run scripts\build-windows.ps1 first." }
Write-Host "$found plugins collected (expected $($plugins.Count))"

# 2. find NSIS, install it if needed
$makensis = (Get-Command makensis -ErrorAction SilentlyContinue).Source
if (-not $makensis) {
  foreach ($p in "${env:ProgramFiles(x86)}\NSIS\makensis.exe", "$env:ProgramFiles\NSIS\makensis.exe") { if (Test-Path $p) { $makensis = $p } }
}
if (-not $makensis) {
  Write-Host "NSIS is not installed, installing it with winget ..."
  winget install -e --id NSIS.NSIS --accept-package-agreements --accept-source-agreements
  foreach ($p in "${env:ProgramFiles(x86)}\NSIS\makensis.exe", "$env:ProgramFiles\NSIS\makensis.exe") { if (Test-Path $p) { $makensis = $p } }
  if (-not $makensis) { throw "NSIS could not be installed. Get it from https://nsis.sourceforge.io and run this again." }
}

# 3. build the setup
New-Item -ItemType Directory -Force -Path dist | Out-Null
$out = Join-Path (Get-Location) "dist\Mikser-Windows-Setup.exe"
& $makensis /V2 "/DVERSION=$version" "/DSTAGE=$stage" "/DOUTFILE=$out" installers\windows\mikser.nsi
if ($LASTEXITCODE -ne 0) { throw "makensis failed" }
Write-Host "`nDone: $out  (Mikser $version, $found plugins)"
Write-Host "Upload:  scp `"$out`" root@89.144.55.18:/var/lib/mikser/downloads/"
