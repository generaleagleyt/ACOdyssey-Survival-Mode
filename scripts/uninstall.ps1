# Removes the Survival mod from the game. Use -All to also delete its settings, meter values and log.
param(
    [string]$Game = "F:\SteamLibrary\steamapps\common\Assassins Creed Odyssey",
    [switch]$All
)
$ErrorActionPreference = "Stop"
if (Get-Process ACOdyssey -ErrorAction SilentlyContinue) { throw "The game is running. Close it first." }
$plugins = Join-Path $Game "plugins"
$files = @("Survival.asi")
if ($All) { $files += "Survival.ini", "Survival.state", "Survival.state.tmp", "Survival.log" }
foreach ($f in $files) {
    $p = Join-Path $plugins $f
    if (Test-Path $p) { Remove-Item $p; Write-Host "Removed $p" }
}
if (-not $All) { Write-Host "Kept Survival.ini/.state/.log (use -All to remove them too)" }
# The plugins folder and the ASI Loader (dinput8.dll) are left in place for other mods.
