# VerdantVoice virtual audio driver uninstaller (run as Administrator)
$ErrorActionPreference = "Stop"
$pkg = Join-Path $PSScriptRoot "virtual-audio-driver\x64\Release\package"

if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Start-Process pwsh "-ExecutionPolicy Bypass -File `"$PSCommandPath`"" -Verb RunAs
    exit
}

& "$pkg\devcon.exe" remove "ROOT\VerdantVoiceAudio"

# Remove the driver package from the driver store
$infName = (pnputil /enum-drivers | Select-String -Context 0,5 "virtualaudiodriver.inf" | ForEach-Object { $_.Line })
pnputil /enum-drivers | ForEach-Object {
    if ($_ -match "Published Name\s*:\s*(oem\d+\.inf)") { $script:lastOem = $Matches[1] }
    if ($_ -match "virtualaudiodriver" -and $script:lastOem) {
        Write-Host "Removing $($script:lastOem)"
        pnputil /delete-driver $script:lastOem /force | Out-Null
        $script:lastOem = $null
    }
}

Write-Host "VerdantVoice virtual audio devices removed." -ForegroundColor Green
Write-Host "Optional: disable test signing with:  bcdedit /set testsigning off  (then reboot)"
pause
