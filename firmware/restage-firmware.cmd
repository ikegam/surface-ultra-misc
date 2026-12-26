@echo off
rem Re-stage Surface firmware updates that Windows staged but never handed to UEFI.
rem Run in Windows as administrator, with Secure Boot ON. Then Restart (not Shut down).
net session >nul 2>&1 || (echo Please run as administrator. & pause & exit /b 1)
powershell -NoProfile -Command "if (-not (Confirm-SecureBootUEFI)) { Write-Host 'Secure Boot is OFF: turn it on in the Surface UEFI first.'; exit 1 }" || (pause & exit /b 1)
rem every firmware resource device with a problem code (typically Code 10 after a failed attempt)
for /f "usebackq delims=" %%I in (`powershell -NoProfile -Command "Get-PnpDevice -Class Firmware | Where-Object { $_.InstanceId -like 'UEFI\RES_*' -and $_.Problem -ne 0 } | ForEach-Object InstanceId"`) do (
  echo remove %%I
  pnputil /remove-device "%%I"
)
pnputil /scan-devices
timeout /t 15 /nobreak >nul
powershell -NoProfile -Command "Get-ChildItem 'HKLM:\SYSTEM\CurrentControlSet\Control\FirmwareResources' | ForEach-Object { $i = Get-ItemProperty $_.PSPath; '{0} ver=0x{1:X} status=0x{2:X}' -f $_.PSChildName, $i.Version, $i.LastAttemptStatus }"
echo.
echo Now Restart Windows. Watch for the Surface logo with a progress bar; do not press the power button.
pause
