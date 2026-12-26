# Fatboard – build everything on your own Windows PC and install the VST3s.
# Needs: Visual Studio 2022 or 2026 (workload "Desktop development with C++"), CMake (4.2 or newer for VS 2026), Git.
# Run in PowerShell from the repo folder:   powershell -ExecutionPolicy Bypass -File scripts\build-windows.ps1
# First run takes 15-30 minutes (it downloads and compiles JUCE); later runs only rebuild what changed.
$ErrorActionPreference = "Stop"
Set-Location (Split-Path $PSScriptRoot -Parent)
git pull --ff-only
# No fixed generator: CMake takes the newest Visual Studio it finds.
cmake -B build -A x64
if ($LASTEXITCODE -ne 0) { throw "cmake configure failed" }
cmake --build build --config Release --target Scrub_All ScrubPro_All Harun_All Smash_All Sog_All Samt_All Funke_All Dig_All Tap_All Platz_All Biss_All Echo_All Zwilling_All Glut_All Ton_All DeEss_All Verb_All Limit_All Shot_All --parallel
if ($LASTEXITCODE -ne 0) { throw "build failed" }

$dest = "$env:CommonProgramFiles\VST3"
$plugins = "Scrub","ScrubPro","Harun","Smash","Sog","Samt","Funke","Dig","Tap","Platz","Biss","Echo","Zwilling","Glut","Ton","DeEss","Verb","Limit","Shot","Pinsel","Eq","Comp","Multi","Loud","Harmony","Rummelo"
try {
  New-Item -ItemType Directory -Force -Path $dest | Out-Null
  # the plugins were renamed (Ton is now "Mikser Tune" and so on): take the old-named copies away so nothing shows up twice
  foreach ($o in "Scrub","Scrub Pro","Harun","Smash","Sog","Samt","Funke","Dig","Tap","Platz","Biss","Echo","Zwilling","Glut","Ton","FB Clean","FB Clean Pro","FB Stack","FB Drum Bus","FB Swell","FB Smooth Comp","FB Ideas","FB Sampler","FB Finger Drums","FB Duck","FB Fast Comp","FB Delay","FB Double","FB Drive","FB Tune","FB De-Ess","FB Reverb","FB Limit","FB One-Shot") { $p = Join-Path $dest "$o.vst3"; if (Test-Path $p) { Remove-Item -Recurse -Force $p; Write-Host "removed old $o.vst3" } }
  foreach ($t in $plugins) {
    Get-ChildItem "build\${t}_artefacts\Release\VST3" -Filter "Mikser *.vst3" | ForEach-Object {
      $target = Join-Path $dest $_.Name
      if (Test-Path $target) { Remove-Item -Recurse -Force $target }
      Copy-Item -Recurse $_.FullName $target
      Write-Host "installed $($_.Name)"
    }
  }
  Write-Host "`nDone. Close FL Studio, open it again and rescan plugins (Mikser Sampler and Mikser One-Shot are instruments: Channel Rack. Mikser Duck goes on the beat bus, vocal on its sidechain)."
} catch {
  Write-Host "`nBuilt, but could not copy into $dest (needs admin, or FL Studio has a plugin open)."
  Write-Host "Close FL Studio, open PowerShell as administrator and run this script again."
  Write-Host "The built plugins are in build\<Name>_artefacts\Release\VST3"
}
