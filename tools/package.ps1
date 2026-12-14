# The release (REQUIREMENTS.md section 16, Files on disk): dist\SalesManager-<version>.zip, holding SalesManager.exe
# with the Qt files windeployqt gathers (only the SQLite driver), a qt.conf, the text and theme files, a README for
# shops, the glossary, the third-party notices and the licence texts. SalesKeygen.exe, key files, logs and data are
# never put in, and the script checks the folder before zipping it.
#
# Build first (CLAUDE.md, Toolchain), then from the repository root:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\package.ps1
# It refuses while the vendor public key is still the mock one (FR-L7); -AllowMockKey makes a zip for testing, whose
# name ends in -MOCK-KEY.

param(
    [string]$Build = "",
    [string]$Qt = "C:\Qt\5.12.12\mingw73_64",
    [string]$MinGW = "C:\Qt\Tools\mingw730_64",
    [switch]$AllowMockKey
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if ($Build -eq "") { $Build = Join-Path $root "build" }

function Read-Define([string]$text, [string]$name) {
    $m = [regex]::Match($text, "#define\s+$name\s+`"([0-9a-fA-F]*)`"")
    if (-not $m.Success) { throw "$name isn't in vendorpublickey.h." }
    return $m.Groups[1].Value.ToLowerInvariant()
}

# The version, from common.pri.
$common = Get-Content -Raw (Join-Path $root "common.pri")
$versionMatch = [regex]::Match($common, "SM_VERSION\s*=\s*([0-9][0-9.]*)")
if (-not $versionMatch.Success) { throw "SM_VERSION isn't in common.pri." }
$version = $versionMatch.Groups[1].Value

# The vendor public key must be a real one.
$keyHeader = Get-Content -Raw (Join-Path $root "src\core\licence\vendorpublickey.h")
$vendorKey = Read-Define $keyHeader "SM_VENDOR_PUBLIC_KEY"
$mockKey = Read-Define $keyHeader "SM_MOCK_VENDOR_PUBLIC_KEY"
$name = "SalesManager-$version"
if ($vendorKey -eq $mockKey) {
    if (-not $AllowMockKey) {
        throw ("The vendor public key is still the MOCK key from SalesKeygen\. Put a real one in " +
               "src\core\licence\vendorpublickey.h and rebuild (SalesKeygen\README.md), or pass -AllowMockKey " +
               "for a test release.")
    }
    $name = "$name-MOCK-KEY"
    Write-Warning "Making a test release with the MOCK vendor key: anyone with the repository can make keys for it."
}
if ($vendorKey -match "^0+$") { throw "The vendor public key is the all-zero placeholder, which accepts no key." }

$program = Join-Path $Build "bin\SalesManager.exe"
if (-not (Test-Path $program)) { throw "$program isn't built yet." }

$dist = Join-Path $root "dist"
$folder = Join-Path $dist $name
if (Test-Path $folder) { Remove-Item -Recurse -Force $folder }
New-Item -ItemType Directory -Force $folder | Out-Null
Copy-Item $program $folder

# Qt's libraries and plugins, and the compiler's runtime.
$env:PATH = "$MinGW\bin;$Qt\bin;$env:PATH"
& (Join-Path $Qt "bin\windeployqt.exe") --release --compiler-runtime --no-translations --no-system-d3d-compiler `
    --no-opengl-sw --no-angle --no-quick-import (Join-Path $folder "SalesManager.exe") | Out-Null
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed ($LASTEXITCODE)." }
Get-ChildItem (Join-Path $folder "sqldrivers") -Filter "*.dll" | Where-Object { $_.Name -ne "qsqlite.dll" } |
    Remove-Item -Force
foreach ($needed in @("Qt5Core.dll", "Qt5Gui.dll", "Qt5Widgets.dll", "Qt5Sql.dll", "Qt5PrintSupport.dll",
                      "Qt5Svg.dll", "platforms\qwindows.dll", "sqldrivers\qsqlite.dll",
                      "printsupport\windowsprintersupport.dll", "iconengines\qsvgicon.dll",
                      "libgcc_s_seh-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll")) {
    if (-not (Test-Path (Join-Path $folder $needed))) { throw "$needed is missing from the release." }
}

# The Qt5Core.dll of this Qt has another machine's install path built in: point Qt at the folders beside the program.
Set-Content -Encoding ascii -Path (Join-Path $folder "qt.conf") -Value "[Paths]`r`nPrefix=.`r`nPlugins=.`r`n"

# The texts and the theme are built into the program too; these copies can be edited to change wording, colours and
# fonts without rebuilding (FR-T1, FR-T2).
New-Item -ItemType Directory -Force (Join-Path $folder "texts") | Out-Null
Copy-Item (Join-Path $root "resources\texts\en.json") (Join-Path $folder "texts")
Copy-Item (Join-Path $root "resources\theme.json") $folder

# For the shop: how to start, the words the app uses, and the notices and licences.
Copy-Item (Join-Path $root "docs\README-release.txt") (Join-Path $folder "README.txt")
Copy-Item (Join-Path $root "docs\GLOSSARY.md") (Join-Path $folder "GLOSSARY.txt")
Copy-Item (Join-Path $root "docs\THIRD-PARTY-NOTICES.txt") $folder
$licences = Join-Path $folder "licences"
New-Item -ItemType Directory -Force $licences | Out-Null
Copy-Item (Join-Path $root "3rdparty\licences\LGPL-3.0.txt") $licences
Copy-Item (Join-Path $root "3rdparty\licences\GPL-3.0.txt") $licences
Copy-Item (Join-Path $MinGW "licenses\gcc\COPYING.RUNTIME") (Join-Path $licences "GCC-RUNTIME-LIBRARY-EXCEPTION.txt")
Copy-Item (Join-Path $MinGW "licenses\winpthreads\COPYING") (Join-Path $licences "winpthreads.txt")
Copy-Item (Join-Path $MinGW "licenses\mingw-w64\COPYING.MinGW-w64-runtime.txt") (Join-Path $licences "MinGW-w64-runtime.txt")
Copy-Item (Join-Path $root "3rdparty\monocypher\LICENCE.md") (Join-Path $licences "Monocypher.txt")

# Nothing of the vendor's or of a shop's.
$forbidden = @("SalesKeygen*", "*.smkey", "issued_keys.csv", "licence.key", "sales.db*", "sales-*.db", "restore-pending*",
               "*.log", "*.lock", "windows.ini")
foreach ($pattern in $forbidden) {
    $found = Get-ChildItem -Path $folder -Recurse -Filter $pattern
    if ($found) { throw "The release must not hold $pattern ($($found[0].FullName))." }
}

$zip = Join-Path $dist "$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path $folder -DestinationPath $zip
$size = [math]::Round((Get-Item $zip).Length / 1MB, 1)
Write-Output "Made $zip ($size MB)."
