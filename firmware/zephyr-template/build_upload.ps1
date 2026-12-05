[CmdletBinding()]
param(
    [string]$HostAddress = "192.168.1.122",
    [Alias("Environment", "Env", "BuildEnvironment")]
    [string]$EnvironmentName = "",
    [switch]$SkipErase
)

$ErrorActionPreference = "Stop"
$ProjectDir = $PSScriptRoot
$RepositoryRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$PlatformIoConfig = Join-Path $ProjectDir "platformio.ini"
$BaseUrl = "http://$($HostAddress.Trim('/'))"

function Get-FirmwareEnvironments {
    if (-not (Test-Path $PlatformIoConfig)) {
        throw "PlatformIO config not found: $PlatformIoConfig"
    }

    $Environments = @()
    foreach ($Line in Get-Content $PlatformIoConfig) {
        if ($Line -match '^\[env:([^\]]+)\]$') {
            $Name = $Matches[1]
            if ($Name -notlike "host-test-*") {
                $Environments += $Name
            }
        }
    }
    if ($Environments.Count -eq 0) {
        throw "No firmware environments found in $PlatformIoConfig"
    }
    return $Environments
}

$AvailableEnvironments = @(Get-FirmwareEnvironments)

if ($EnvironmentName -eq "" -and $AvailableEnvironments -contains $HostAddress) {
    $EnvironmentName = $HostAddress
    $HostAddress = "192.168.1.122"
    $BaseUrl = "http://$($HostAddress.Trim('/'))"
}

if ($EnvironmentName -eq "") {
    Write-Host ""
    Write-Host "Dostepne buildy:"
    for ($Index = 0; $Index -lt $AvailableEnvironments.Count; $Index++) {
        Write-Host ("  {0}) {1}" -f ($Index + 1), $AvailableEnvironments[$Index])
    }

    $Selection = Read-Host "Wybierz build (numer lub nazwa)"
    $Selection = $Selection.Trim()
    if ($Selection -match '^\d+$') {
        $SelectionIndex = [int]$Selection - 1
        if ($SelectionIndex -lt 0 -or $SelectionIndex -ge $AvailableEnvironments.Count) {
            throw "Nieprawidlowy numer builda: $($Selection)"
        }
        $EnvironmentName = $AvailableEnvironments[$SelectionIndex]
    } else {
        $EnvironmentName = $Selection
    }
}

if ($AvailableEnvironments -notcontains $EnvironmentName) {
    throw "Nieznane środowisko '$EnvironmentName'. Dostępne: $($AvailableEnvironments -join ', ')"
}

$BinPath = Join-Path $ProjectDir ".pio\build\$EnvironmentName\zephyr\zephyr.bin"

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
Write-Host "Environment: $EnvironmentName"
Write-Host "> uv run pio run --project-dir `"$ProjectDir`" -e $EnvironmentName"
Push-Location $RepositoryRoot
try {
    & uv run pio run --project-dir $ProjectDir -e $EnvironmentName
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
