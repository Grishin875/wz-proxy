# Runs inside Windows Sandbox
Write-Host "Starting WzProxy..."
Start-Process "C:\WzProxy\WzProxy.exe"
Start-Sleep -Seconds 2

Write-Host "Starting Telegram..."
$TelegramExe = "C:\Telegram\Telegram.exe"
if (Test-Path $TelegramExe) {
    Start-Process $TelegramExe
    Write-Host ""
    Write-Host "Configure Telegram: Settings -> Advanced -> Connection type"
    Write-Host "  Use custom proxy -> SOCKS5 -> 127.0.0.1:1080"
} else {
    Write-Host "ERROR: Telegram.exe not found at $TelegramExe"
}
