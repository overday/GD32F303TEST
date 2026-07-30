param(
    [string]$Project = "gd32f303test",
    [ValidateSet("o1", "o2", "check", "all")]
    [string]$FirmwareRole = "o1",
    [string]$McuVariant = "gd32f303xE",
    [string]$DeviceDefine = "GD32F30X_HD",
    [string]$ToolchainBin = "C:\Program Files (x86)\Arm\GNU Toolchain mingw-w64-i686-arm-none-eabi\bin",
    [string]$ToolchainPrefix = "arm-none-eabi-"
)

$ErrorActionPreference = "Stop"

$Root = Resolve-Path (Join-Path $PSScriptRoot "..")
$Build = Join-Path $Root "build"
$Firmware = Join-Path $Root "GD32F30x_Firmware_Library_V3.0.3\Firmware"
$Cmsis = Join-Path $Firmware "CMSIS"
$GdCmsis = Join-Path $Cmsis "GD\GD32F30x"
$Periph = Join-Path $Firmware "GD32F30x_standard_peripheral"

$Cc = Join-Path $ToolchainBin "${ToolchainPrefix}gcc.exe"
$Objcopy = Join-Path $ToolchainBin "${ToolchainPrefix}objcopy.exe"
$Size = Join-Path $ToolchainBin "${ToolchainPrefix}size.exe"

if (-not (Test-Path $Cc)) {
    $Cc = "${ToolchainPrefix}gcc"
    $Objcopy = "${ToolchainPrefix}objcopy"
    $Size = "${ToolchainPrefix}size"
}

if (-not (Get-Command $Cc -ErrorAction SilentlyContinue)) {
    throw "$Cc was not found. Check ToolchainBin in scripts/build.ps1 or add Arm GNU Toolchain bin directory to PATH."
}

New-Item -ItemType Directory -Force -Path $Build | Out-Null

$includes = @(
    "-I$(Join-Path $Root "include")",
    "-I$(Join-Path $Root "src")",
    "-I$(Join-Path $GdCmsis "Include")",
    "-I$Cmsis",
    "-I$(Join-Path $Periph "Include")"
)

$cpuFlags = @("-mcpu=cortex-m4", "-mthumb")

function Invoke-FirmwareBuild {
    param(
        [ValidateSet("o1", "o2", "check")]
        [string]$Role
    )

    $roleDefine = switch ($Role) {
        "o1" { "-DFIRMWARE_ROLE_O1=1" }
        "o2" { "-DFIRMWARE_ROLE_O2=1" }
        "check" { "-DFIRMWARE_ROLE_CHECK=1" }
    }
    $defines = @("-DUSE_STDPERIPH_DRIVER", "-D$DeviceDefine", $roleDefine)
    $cFlags = $cpuFlags + @("-O0", "-g3", "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra") + $defines + $includes
    $asFlags = $cpuFlags + @("-x", "assembler-with-cpp") + $defines + $includes

    $sources = @()
    $sources += Get-ChildItem -Path (Join-Path $Root "src") -Filter "*.c" -Recurse
    $sources += Get-ChildItem -Path (Join-Path $Periph "Source") -Filter "*.c"
    $sources += Get-Item (Join-Path $GdCmsis "Source\system_gd32f30x.c")

    $objects = @()
    foreach ($src in $sources) {
        $rel = $src.FullName.Substring($Root.Path.Length + 1)
        $obj = Join-Path $Build ("$Role" + "_" + ($rel -replace '[\\/]', '_' -replace '\.c$', '.o'))
        & $Cc @cFlags -c $src.FullName -o $obj
        if ($LASTEXITCODE -ne 0) {
            throw "Compile failed: $($src.FullName)"
        }
        $objects += $obj
    }

    $startup = Join-Path $GdCmsis "Source\GCC\startup_gd32f30x_hd.S"
    $startupObj = Join-Path $Build "$($Role)_startup_gd32f30x_hd.o"
    & $Cc @asFlags -c $startup -o $startupObj
    if ($LASTEXITCODE -ne 0) {
        throw "Assemble failed: $startup"
    }
    $objects += $startupObj

    $projectName = "$Project-$Role"
    $ldScript = Join-Path $GdCmsis "Source\GCC\Ld\$($McuVariant)_flash.ld"
    $elf = Join-Path $Build "$projectName.elf"
    $hex = Join-Path $Build "$projectName.hex"
    $bin = Join-Path $Build "$projectName.bin"
    $map = Join-Path $Build "$projectName.map"

    $ldFlags = $cpuFlags + @(
        "-T$ldScript",
        "-Wl,--gc-sections",
        "-Wl,-Map=$map",
        "--specs=nano.specs",
        "--specs=nosys.specs"
    )

    & $Cc @objects @ldFlags -o $elf
    if ($LASTEXITCODE -ne 0) {
        throw "Link failed: $elf"
    }
    & $Objcopy -O ihex $elf $hex
    if ($LASTEXITCODE -ne 0) {
        throw "HEX generation failed: $hex"
    }
    & $Objcopy -O binary $elf $bin
    if ($LASTEXITCODE -ne 0) {
        throw "BIN generation failed: $bin"
    }
    & $Size $elf
    if ($LASTEXITCODE -ne 0) {
        throw "Size failed: $elf"
    }

    Write-Host "Build complete [$Role]:"
    Write-Host "  $elf"
    Write-Host "  $hex"
    Write-Host "  $bin"
}

if ($FirmwareRole -eq "all") {
    Invoke-FirmwareBuild -Role "o1"
    Invoke-FirmwareBuild -Role "o2"
    Invoke-FirmwareBuild -Role "check"
} else {
    Invoke-FirmwareBuild -Role $FirmwareRole
}
