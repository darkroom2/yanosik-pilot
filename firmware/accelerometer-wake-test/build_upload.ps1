[CmdletBinding()]
param(
    [string]$HostAddress = "192.168.1.122",
    [switch]$SkipErase
)

$ErrorActionPreference = "Stop"
$ProjectDir = $PSScriptRoot
$RepositoryRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$BinPath = Join-Path $ProjectDir ".pio\build\nrf52_dk\zephyr\zephyr.bin"
$BaseUrl = "http://$($HostAddress.Trim('/'))"

function Invoke-SwdRequest {
    param(
        [Parameter(Mandatory)]
        [string]$Url,

        [string[]]$Arguments = @(),

        [switch]$Post
    )

    $CurlArguments = @("--fail", "--silent", "--show-error")
    if ($Post) {
        $CurlArguments += @("-X", "POST")
    }
    $CurlArguments += $Arguments
    $CurlArguments += $Url

    $CurlOutput = (& curl.exe @CurlArguments 2>&1 | ForEach-Object {
        $_.ToString().Trim()
    } | Where-Object { $_ })
    if ($LASTEXITCODE -ne 0) {
        throw "curl.exe failed for $Url (exit code $LASTEXITCODE)"
    }
    if ($CurlOutput) {
        Write-Host "  ESP32: $($CurlOutput -join ' ')"
    }
}

function Write-Step {
    param(
        [Parameter(Mandatory)]
        [string]$Title
    )

    Write-Host ""
    Write-Host "=== $Title ==="
}

Write-Step "1/6 Initialize SWD"
Write-Host "Host: $BaseUrl"
Invoke-SwdRequest -Url "$BaseUrl/set_swd?cmd=init" -Post
Start-Sleep -Seconds 1

if (-not $SkipErase) {
    Write-Step "2/6 Erase nRF52 flash"
    Invoke-SwdRequest -Url "$BaseUrl/set_swd?cmd=erase_all" -Post
    Start-Sleep -Seconds 1
} else {
    Write-Step "2/6 Erase nRF52 flash"
    Write-Host "Skipped (-SkipErase)"
}

Write-Step "3/6 Build zephyr-template"
Write-Host "> uv run pio run --project-dir `"$ProjectDir`" -e nrf52_dk"
Push-Location $RepositoryRoot
try {
    & uv run pio run --project-dir $ProjectDir -e nrf52_dk
    if ($LASTEXITCODE -ne 0) {
        throw "PlatformIO build failed (exit code $LASTEXITCODE)"
    }
} finally {
    Pop-Location
}

if (-not (Test-Path $BinPath)) {
    throw "Zephyr BIN not found: $BinPath"
}

Write-Step "4/6 Upload zephyr.bin"
Write-Host "File: $BinPath"
Invoke-SwdRequest `
    -Url "$BaseUrl/flash_file_direct" `
    -Arguments @(
        "-F", "flash_up_file_offset=0",
        "-F", "flash_file_direct=@$BinPath"
    )
Start-Sleep -Seconds 1

Write-Step "5/6 Reset nRF52"
Invoke-SwdRequest -Url "$BaseUrl/set_swd?cmd=set_reset" -Post
Start-Sleep -Seconds 5

Write-Step "6/6 Read SEGGER RTT logs"
Write-Host "> uv run python tools/read_rtt_logs.py --host `"$BaseUrl`""
Push-Location $RepositoryRoot
try {
    & uv run python tools/read_rtt_logs.py --host $BaseUrl
    if ($LASTEXITCODE -ne 0) {
        throw "RTT log read failed (exit code $LASTEXITCODE)"
    }
} finally {
    Pop-Location
}

Write-Host ""
Write-Host "=== Completed: build, upload and RTT read ==="
