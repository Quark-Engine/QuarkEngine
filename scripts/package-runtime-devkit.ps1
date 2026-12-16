$ErrorActionPreference = "Stop"

$repositoryRoot = Split-Path -Parent $PSScriptRoot
$devkitSource = Join-Path $repositoryRoot "toolchain\windows\devkit"
$archiveToolsSource = Join-Path $repositoryRoot "quark-libs\QuarkCore\external\mingw64\bin"
$archiveOutput = if ($args.Count -gt 0) { $args[0] } else { Join-Path $devkitSource "devkit.zip" }
$archiveOutput = [System.IO.Path]::GetFullPath($archiveOutput)
$zipExecutable = Join-Path $devkitSource "bin\zip.exe"
$tempRoot = [System.IO.Path]::GetFullPath([System.IO.Path]::GetTempPath())
$stageRoot = Join-Path $tempRoot ("QuarkRuntimeDevkit-" + [guid]::NewGuid().ToString("N"))
$stagedDevkit = Join-Path $stageRoot "devkit"
$tempArchive = Join-Path $stageRoot "devkit.zip"

if (-not (Test-Path -LiteralPath (Join-Path $devkitSource "bin\g++.exe")))
{
    throw "The Windows devkit compiler is missing."
}

New-Item -ItemType Directory -Path $stagedDevkit -Force | Out-Null

function Copy-DevkitFile([string]$relativePath)
{
    $sourcePath = Join-Path $devkitSource $relativePath
    $targetPath = Join-Path $stagedDevkit $relativePath
    $targetDirectory = Split-Path -Parent $targetPath
    New-Item -ItemType Directory -Path $targetDirectory -Force | Out-Null
    Copy-Item -LiteralPath $sourcePath -Destination $targetPath -Force
}

try
{
    foreach ($name in @("cmake.exe", "ninja.exe", "g++.exe", "gcc.exe", "cpp.exe", "windres.exe",
                        "as.exe", "ld.exe", "dlltool.exe"))
    {
        Copy-DevkitFile (Join-Path "bin" $name)
    }

    foreach ($name in @("ar.exe", "ranlib.exe"))
    {
        $sourcePath = Join-Path $archiveToolsSource $name
        if (-not (Test-Path -LiteralPath $sourcePath))
        {
            throw "Required MinGW archive tool is missing: $sourcePath"
        }
        $targetPath = Join-Path $stagedDevkit (Join-Path "bin" $name)
        Copy-Item -LiteralPath $sourcePath -Destination $targetPath -Force
    }

    Copy-Item -LiteralPath (Join-Path $devkitSource "include") `
        -Destination (Join-Path $stagedDevkit "include") -Recurse
    Copy-Item -LiteralPath (Join-Path $devkitSource "share\cmake-4.4") `
        -Destination (Join-Path $stagedDevkit "share\cmake-4.4") -Recurse
    Copy-Item -LiteralPath (Join-Path $devkitSource "share\licenses") `
        -Destination (Join-Path $stagedDevkit "share\licenses") -Recurse

    $gccVersion = "lib\gcc\x86_64-w64-mingw32\16.2.0"
    $gccSource = Join-Path $devkitSource $gccVersion
    $gccDestination = Join-Path $stagedDevkit $gccVersion
    New-Item -ItemType Directory -Path $gccDestination -Force | Out-Null
    Get-ChildItem -LiteralPath $gccSource -Force |
        Where-Object { $_.Name -notin @("32", "finclude") } |
        Copy-Item -Destination $gccDestination -Recurse -Force

    $gccLibexec = "libexec\gcc\x86_64-w64-mingw32\16.2.0"
    foreach ($name in @("cc1.exe", "cc1plus.exe", "collect2.exe", "lto-wrapper.exe", "g++-mapper-server.exe"))
    {
        Copy-DevkitFile (Join-Path $gccLibexec $name)
    }

    foreach ($name in @("crt2.o", "dllcrt2.o", "libmingw32.a", "libmingwex.a", "libmsvcrt.a", "libkernel32.a",
                        "libpthread.a", "libadvapi32.a", "libshell32.a", "libuser32.a", "libgdi32.a",
                        "libwinspool.a", "libole32.a", "liboleaut32.a", "libuuid.a", "libcomdlg32.a"))
    {
        Copy-DevkitFile (Join-Path "lib" $name)
    }

    if (Test-Path -LiteralPath $zipExecutable)
    {
        Push-Location $stageRoot
        try
        {
            & $zipExecutable -9 -q -r $tempArchive "devkit"
            if ($LASTEXITCODE -ne 0)
            {
                throw "Failed to compress the Windows runtime devkit."
            }
        }
        finally
        {
            Pop-Location
        }
    }
    else
    {
        Compress-Archive -Path $stagedDevkit -DestinationPath $tempArchive -CompressionLevel Optimal
    }

    $archiveInfo = Get-Item -LiteralPath $tempArchive
    if ($archiveInfo.Length -ge 80MB)
    {
        throw ("Compressed runtime devkit is {0:N1} MB; the maximum is 80 MB." -f ($archiveInfo.Length / 1MB))
    }

    $archiveDirectory = Split-Path -Parent $archiveOutput
    New-Item -ItemType Directory -Path $archiveDirectory -Force | Out-Null
    Move-Item -LiteralPath $tempArchive -Destination $archiveOutput -Force
    $finalArchive = Get-Item -LiteralPath $archiveOutput
    Write-Output ("Created {0} ({1:N1} MB)." -f $archiveOutput, ($finalArchive.Length / 1MB))
}
finally
{
    $resolvedStage = (Resolve-Path -LiteralPath $stageRoot -ErrorAction SilentlyContinue).Path
    if ($resolvedStage -and $resolvedStage.StartsWith($tempRoot, [System.StringComparison]::OrdinalIgnoreCase))
    {
        Remove-Item -LiteralPath $resolvedStage -Recurse -Force
    }
}
