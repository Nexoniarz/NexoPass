# SPDX-License-Identifier: Apache-2.0
# Installs an .msi over the last Java version, opens the window, removes it.
param([Parameter(Mandatory)][string]$Msi)
$ErrorActionPreference = 'Stop'
$log = Join-Path $env:RUNNER_TEMP 'msi.log'

function Invoke-Msi([string[]]$Arguments) {
  $p = Start-Process msiexec -ArgumentList ($Arguments + @('/qn', '/l*v', "`"$log`"")) -Wait -PassThru
  if ($p.ExitCode) { Get-Content $log -Tail 60; throw "msiexec $Arguments failed: $($p.ExitCode)" }
}
function Get-Installed {
  Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*', 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*' -ErrorAction SilentlyContinue |
    Where-Object { $_.PSObject.Properties['DisplayName'] -and $_.DisplayName -eq 'NexoPass' }
}

# 26.12.02 is the last release made with Java. An update must replace it.
$old = Join-Path $env:RUNNER_TEMP 'old.msi'
Invoke-WebRequest 'https://github.com/Nexoniarz/NexoPass/releases/download/v26.12.02/NexoPass-26.12.02.msi' -OutFile $old
Invoke-Msi @('/i', "`"$old`"")
Write-Host "Before: $(Get-Installed | ForEach-Object DisplayVersion)"
Invoke-Msi @('/i', "`"$Msi`"")
$now = @(Get-Installed)
Write-Host "After: $($now | ForEach-Object DisplayVersion)"
if ($now.Count -ne 1) { throw "$($now.Count) versions are installed, not 1" }

$exe = Join-Path $env:LOCALAPPDATA 'Programs\NexoPass\NexoPass.exe'
$env:NEXOPASS_HOME = Join-Path $env:RUNNER_TEMP 'NexoPass smoke test'
$app = Start-Process $exe -PassThru
try {
  for ($i = 0; ; $i++) {
    Start-Sleep -Milliseconds 500
    $app.Refresh()
    if ($app.HasExited) { throw "The program ended early: $($app.ExitCode)" }
    if ($app.MainWindowTitle -eq 'NexoPass' -and $app.Responding) { break }
    if ($i -gt 60) { throw 'No window after 30 seconds' }
  }
  Write-Host 'The window is open'
} finally {
  if (!$app.HasExited) { $app.Kill(); $app.WaitForExit() }
}

Invoke-Msi @('/x', "`"$Msi`"")
if (Test-Path $exe) { throw 'Removing it left the program behind' }
Write-Host 'Removed'
