# Installs the freshly built Survival.asi into the game's plugins folder.
# Keeps your existing Survival.ini and Survival.state (settings and meter values).
param(
    [string]$Game = "F:\SteamLibrary\steamapps\common\Assassins Creed Odyssey"
)
$ErrorActionPreference = "Stop"
$built = Join-Path $PSScriptRoot "..\build\Release\Survival.asi"
if (-not (Test-Path $built)) { throw "No build found at $built. Build first." }
if (-not (Test-Path (Join-Path $Game "ACOdyssey.exe"))) { throw "ACOdyssey.exe not found in $Game" }
if (-not (Test-Path (Join-Path $Game "dinput8.dll"))) { Write-Warning "No dinput8.dll (ASI Loader) in the game folder: the plugin will not load." }
if (Get-Process ACOdyssey -ErrorAction SilentlyContinue) { throw "The game is running. Close it first." }

$plugins = Join-Path $Game "plugins"
New-Item -ItemType Directory -Force $plugins | Out-Null
Copy-Item $built (Join-Path $plugins "Survival.asi") -Force
Write-Host "Installed: $plugins\Survival.asi"
# The ACO Mod Menu's page file for this mod (harmless without the Mod Menu).
New-Item -ItemType Directory -Force (Join-Path $plugins "ModMenu") | Out-Null
Copy-Item (Join-Path $PSScriptRoot "..\data\ModMenu\Survival Mode.ini") (Join-Path $plugins "ModMenu\Survival Mode.ini") -Force
Write-Host "Installed: $plugins\ModMenu\Survival Mode.ini"
if (Test-Path (Join-Path $plugins "Survival.ini")) { Write-Host "Kept your Survival.ini" }
else { Write-Host "Survival.ini will be created with defaults on first launch" }
# The optional Forger patch: Forger offers an update when the file's patch versions go up.
$forger = Join-Path $Game "ForgerPatches"
$patch = Join-Path $PSScriptRoot "..\data\Survival Mod.forger2"
if ((Test-Path $forger) -and (Test-Path $patch)) {
    Copy-Item $patch (Join-Path $forger "Survival Mod.forger2") -Force
    Write-Host "Updated: $forger\Survival Mod.forger2 (re-apply it in Forger if it shows an update)"
}
Write-Host "After playing, the log is at: $plugins\Survival.log"
