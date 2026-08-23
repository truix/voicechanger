# VerdantVoice virtual audio driver installer
# Creates the "VerdantVoice Output" speaker and "VerdantVoice Microphone" devices.
#
# REQUIREMENTS
#   - Run as Administrator
#   - Test signing mode must be ON (this script offers to enable it; a reboot
#     is required afterwards). The driver is signed with a WDK test certificate;
#     production distribution would need an EV certificate + Microsoft
#     attestation signing instead.

$ErrorActionPreference = "Stop"
$pkg = Join-Path $PSScriptRoot "virtual-audio-driver\x64\Release\package"

if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host "Re-launching elevated..." -ForegroundColor Yellow
    Start-Process pwsh "-ExecutionPolicy Bypass -File `"$PSCommandPath`"" -Verb RunAs
    exit
}

# 1) Check test signing
$bcd = bcdedit /enum "{current}" | Out-String
if ($bcd -notmatch "testsigning\s+Yes") {
    Write-Host "Test signing is OFF. The test-signed driver cannot load without it." -ForegroundColor Yellow
    $ans = Read-Host "Enable test signing now? A REBOOT will be required. (y/n)"
    if ($ans -eq "y") {
        bcdedit /set testsigning on
        Write-Host "Test signing enabled. REBOOT, then run this script again." -ForegroundColor Green
    } else {
        Write-Host "Aborted - driver not installed." -ForegroundColor Red
    }
    pause
    exit
}

# 2) Trust the test certificate (removes install prompt + allows load)
Write-Host "Installing test certificate..." -ForegroundColor Cyan
certutil -addstore -f Root  "$pkg\VirtualAudioDriver.cer" | Out-Null
certutil -addstore -f TrustedPublisher "$pkg\VirtualAudioDriver.cer" | Out-Null

# 3) Install the driver package and create the root-enumerated device
Write-Host "Installing VerdantVoice virtual audio devices..." -ForegroundColor Cyan
& "$pkg\devcon.exe" install "$pkg\VirtualAudioDriver.inf" "ROOT\VerdantVoiceAudio"

Write-Host ""
Write-Host "Done. Check Sound settings for 'VerdantVoice Output' and 'VerdantVoice Microphone'." -ForegroundColor Green
Write-Host "In VerdantVoice: set Output to 'VerdantVoice Output'."
Write-Host "In OBS/Discord:  set Microphone to 'VerdantVoice Microphone'."
pause
