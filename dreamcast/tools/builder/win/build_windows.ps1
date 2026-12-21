<#
KLANG! for Windows x64: the app and its installer, built from a kit (phase WINEXE). The same steps as .github/workflows/windows.yml, for your PC.

  powershell -ExecutionPolicy Bypass -File dreamcast\tools\builder\win\build_windows.ps1 -Kit C:\path\KLANG-0.1-windows.zip [-Mkdcdisc C:\path\mkdcdisc.exe]

What it does, in order (each step stops the script on a failure):
  1. checks Python 3.13+ (x64, with tkinter), MSYS2's MinGW-w64 gcc, Inno Setup 6, and makes a venv with PyInstaller;
  2. builds mkdcdisc from source (https://gitlab.com/simulant/mkdcdisc at commit 2b98b0d) in MSYS2's MINGW64, unless -Mkdcdisc is given;
  3. unpacks the kit (the Mac's payload data: no game data) and runs its pc_setup.py: the helper programs built here with the converter's
     flags (-ffp-contract=off and the rest), mkdcdisc beside them;
  4. the determinism check: test vectors through each helper, compared with the Mac's recorded outputs (win\vectors-mac.json): a difference stops it;
  5. PyInstaller: dist\KLANG\KLANG.exe (the window) and klang-cli.exe; a smoke run of klang-cli; the windowed program's helpers open no console window (no_console.py);
  6. Inno Setup: dist\KLANG-<version>-setup.exe and its SHA-256.
Needs the internet once (pip, MSYS2 packages, mkdcdisc's source). Nothing of Halo is read or needed: the kit holds none.
#>
param(
    [Parameter(Mandatory = $true)][string]$Kit,
    [string]$Mkdcdisc = "",
    [string]$Msys2 = "C:\msys64",
    [string]$Iscc = "",
    [string]$Work = "",
    [string]$MkdcdiscCommit = "2b98b0d",
    [switch]$SkipInstaller
)
$ErrorActionPreference = "Stop"
$Root = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..\..")).Path
if (-not $Work) { $Work = Join-Path $Root "build\windows" }
$Builder = Join-Path $Root "dreamcast\tools\builder"
$Dist = Join-Path $Root "dist"

function Step($text) { Write-Host "`n== $text" -ForegroundColor Cyan }
function Run($exe, [string[]]$arguments) {
    Write-Host "> $exe $($arguments -join ' ')"
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "$exe failed (exit $LASTEXITCODE)" }
}

Step "1. the tools"
$pyExe = $null
$pyArgs = @()
foreach ($c in @(@{ exe = "py"; args = @("-3.13") }, @{ exe = "py"; args = @("-3.14") }, @{ exe = "python"; args = @() })) {
    try {
        $version = & $c.exe @($c.args) -c "import sys, tkinter; print('%d.%d %s' % (sys.version_info[0], sys.version_info[1], sys.maxsize > 2**32))" 2>$null
        if ($LASTEXITCODE -eq 0 -and $version -match "^3\.(\d+) True") {
            if ([int]$Matches[1] -ge 13) { $pyExe = $c.exe; $pyArgs = @($c.args); break }
        }
    } catch { }
}
if (-not $pyExe) { throw "Python 3.13 or later (64-bit, with tcl/tk) was not found: winget install Python.Python.3.13" }
Write-Host "python: $pyExe $($pyArgs -join ' ')"
$gcc = Join-Path $Msys2 "mingw64\bin\gcc.exe"
if (-not (Test-Path $gcc)) { throw "MSYS2's MinGW-w64 gcc is not at $gcc (winget install MSYS2.MSYS2, then the pacman line in the notes below)" }
$env:PATH = (Join-Path $Msys2 "mingw64\bin") + ";" + $env:PATH
if (-not $SkipInstaller) {
    if (-not $Iscc) {
        $Iscc = (@("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe", "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1)
    }
    if (-not $Iscc) { throw "Inno Setup 6 was not found: winget install JRSoftware.InnoSetup (or -Iscc PATH, or -SkipInstaller)" }
}
New-Item -ItemType Directory -Force $Work | Out-Null
$venv = Join-Path $Work "venv"
if (-not (Test-Path (Join-Path $venv "Scripts\python.exe"))) { Run $pyExe ($pyArgs + @("-m", "venv", $venv)) }
$vpy = Join-Path $venv "Scripts\python.exe"
Run $vpy @("-m", "pip", "install", "--quiet", "--upgrade", "pip", "pyinstaller", "pillow")

Step "2. mkdcdisc"
if (-not $Mkdcdisc) {
    $src = Join-Path $Work "mkdcdisc"
    $bash = Join-Path $Msys2 "usr\bin\bash.exe"
    $env:MSYSTEM = "MINGW64"
    $PxPatch = (Resolve-Path (Join-Path $PSScriptRoot "..\mkdcdisc-px.patch")).Path
    $script = @"
set -e
pacman --noconfirm -S --needed git mingw-w64-x86_64-autotools mingw-w64-x86_64-gcc mingw-w64-x86_64-libtool mingw-w64-x86_64-make mingw-w64-x86_64-libiconv mingw-w64-x86_64-libpng mingw-w64-x86_64-git mingw-w64-x86_64-meson
cd "`$(cygpath -u '$Work')"
[ -d mkdcdisc ] || git clone https://gitlab.com/simulant/mkdcdisc
cd mkdcdisc
git checkout $MkdcdiscCommit
patch="`$(cygpath -u '$PxPatch')"
git apply --ignore-whitespace --check -R "`$patch" 2>/dev/null || git apply --ignore-whitespace "`$patch"
[ -d builddir ] || meson setup builddir
meson compile -C builddir
"@
    Run $bash @("-lc", $script)
    $Mkdcdisc = Join-Path $src "builddir\mkdcdisc.exe"
}
if (-not (Test-Path $Mkdcdisc)) { throw "mkdcdisc.exe is not at $Mkdcdisc" }

Step "3. the kit, and the helper programs built here"
$kitDir = Join-Path $Work "kit"
if (Test-Path $kitDir) { Remove-Item -Recurse -Force $kitDir }
Expand-Archive -Path $Kit -DestinationPath $kitDir
$kitRoot = (Get-ChildItem $kitDir -Directory | Select-Object -First 1).FullName
if (-not (Test-Path (Join-Path $kitRoot "pc_setup.py"))) { throw "$Kit does not look like a KLANG kit (no pc_setup.py)" }
Run $vpy @((Join-Path $kitRoot "pc_setup.py"), "--mkdcdisc", $Mkdcdisc)
$payload = Join-Path $kitRoot "payload"

Step "4. the determinism check (test vectors through each helper, against the Mac's outputs)"
Run $vpy @((Join-Path $PSScriptRoot "determinism_vectors.py"), "--tree", (Join-Path $payload "tree"), "--check", (Join-Path $PSScriptRoot "vectors-mac.json"))

Step "5. KLANG.exe (PyInstaller)"
$env:KLANG_PAYLOAD = $payload
if (Test-Path $Dist) { Remove-Item -Recurse -Force $Dist }
Run $vpy @("-m", "PyInstaller", "--noconfirm", "--distpath", $Dist, "--workpath", (Join-Path $Work "pyi"), (Join-Path $PSScriptRoot "KLANG.spec"))
$app = Join-Path $Dist "KLANG"
if (-not (Test-Path (Join-Path $app "KLANG.exe"))) { throw "PyInstaller did not make $app\KLANG.exe" }
# (a smoke run: the command line starts and refuses a path that is nothing)
$out = & (Join-Path $app "klang-cli.exe") "C:\no\such\image.iso" "--check" 2>&1 | Out-String
if ($out -notmatch "Nothing is at") { throw "klang-cli.exe did not answer as expected: $out" }
Write-Host "klang-cli.exe answered: $($out.Trim())"
# the windowed program starts a console helper (through a fresh copy of itself, as --worker does) and no console window opens: the helper, klang-cli.exe,
# reports whether it has a console window (none, under CREATE_NO_WINDOW; run from this shell it has one: printed for the record)
$control = & (Join-Path $app "klang-cli.exe") "--console-report" 2>&1 | Out-String
Write-Host "klang-cli.exe run from this shell: $($control.Trim())"
$selftest = Join-Path $Work "selftest-no-console.txt"
Remove-Item -ErrorAction SilentlyContinue $selftest, "$selftest.child"
$p = Start-Process -FilePath (Join-Path $app "KLANG.exe") -ArgumentList @("--selftest-no-console", $selftest) -Wait -PassThru
$verdict = if (Test-Path $selftest) { (Get-Content $selftest -Raw).Trim() } else { "no answer (exit $($p.ExitCode))" }
if ($verdict -ne "ok") { throw "the windowed program's helper opened a console window: $verdict" }
Write-Host "windowed KLANG.exe -> KLANG.exe -> klang-cli.exe: no console window (CREATE_NO_WINDOW)"
# the window draws smooth (tk_raster.py: Pillow, PNG images with alpha on the canvas) and at the screen's scale: the windowed program makes its window, draws the
# home screen and reports what it drew
$smooth = Join-Path $Work "selftest-smooth.txt"
Remove-Item -ErrorAction SilentlyContinue $smooth
$p = Start-Process -FilePath (Join-Path $app "KLANG.exe") -ArgumentList @("--selftest-smooth", $smooth) -Wait -PassThru
$verdict = if (Test-Path $smooth) { (Get-Content $smooth -Raw).Trim() } else { "no answer (exit $($p.ExitCode))" }
if ($verdict -notmatch "^ok") { throw "the window did not draw smooth: $verdict" }
Write-Host "windowed KLANG.exe drew the home screen: $verdict"

if ($SkipInstaller) { Write-Host "`nthe app is at $app (installer skipped)"; return }
Step "6. the installer (Inno Setup)"
$release = (Get-Content (Join-Path $payload "recipe.json") -Raw | ConvertFrom-Json).release
if (-not $release) { $release = "0.1" }
Run $Iscc @("/DAppVersion=$release", "/DDistDir=$app", "/DOutDir=$Dist", (Join-Path $PSScriptRoot "KLANG.iss"))
$setup = Join-Path $Dist "KLANG-$release-setup.exe"
$hash = (Get-FileHash $setup -Algorithm SHA256).Hash.ToLower()
"$hash  KLANG-$release-setup.exe" | Set-Content (Join-Path $Dist "KLANG-$release-setup.exe.sha256") -Encoding ascii
Write-Host "`nthe installer: $setup ($([math]::Round((Get-Item $setup).Length / 1MB, 1)) MB), sha256 $hash"
Write-Host "Windows SmartScreen will warn on this unsigned installer: More info, then Run anyway."
