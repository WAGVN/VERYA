param(
	[Parameter(Mandatory = $true)][string]$SourceDir,
	[Parameter(Mandatory = $true)][string]$BuildDir,
	[Parameter(Mandatory = $true)][string]$InstallDir,
	[Parameter(Mandatory = $true)][string]$StampContent
)

$ErrorActionPreference = "Stop"

$requiredLibs = @("avformat.lib", "avcodec.lib", "avutil.lib", "swscale.lib", "swresample.lib")
$stampFile = Join-Path $InstallDir "build.stamp"
$libDir = Join-Path $InstallDir "lib"

if (Test-Path $stampFile) {
	$existingStamp = (Get-Content -Path $stampFile -Raw).Trim()
	$allPresent = $true
	foreach ($lib in $requiredLibs) {
		if (-not (Test-Path (Join-Path $libDir $lib))) {
			$allPresent = $false
			break
		}
	}
	if ($existingStamp -eq $StampContent.Trim() -and $allPresent) {
		Write-Host "[FFmpegStatic] Cached static MSVC libraries are up to date in $InstallDir"
		exit 0
	}
}

function Convert-ToMsysPath([string]$winPath) {
	$full = [System.IO.Path]::GetFullPath($winPath)
	$norm = $full -replace '\\', '/'
	if ($norm -match '^([A-Za-z]):/(.*)$') {
		return "/" + $Matches[1].ToLowerInvariant() + "/" + $Matches[2]
	}
	return $norm
}

# Locate MSYS2
$msysCandidates = @()
if ($env:MSYS2_ROOT) { $msysCandidates += $env:MSYS2_ROOT }
$msysCandidates += @("C:\msys64", "C:\tools\msys64", "D:\msys64")
$msysRoot = $null
foreach ($c in $msysCandidates) {
	if ($c -and (Test-Path (Join-Path $c "usr\bin\bash.exe"))) {
		$msysRoot = $c
		break
	}
}
if (-not $msysRoot) {
	Write-Error "MSYS2 not found (checked C:\msys64 and MSYS2_ROOT). Install MSYS2 to build static FFmpeg with MSVC."
	exit 1
}

$msysUsrBin = Join-Path $msysRoot "usr\bin"
$bashExe = Join-Path $msysUsrBin "bash.exe"
$pacmanExe = Join-Path $msysUsrBin "pacman.exe"

# Ensure make, diffutils (cmp), and nasm are available in MSYS2
$needMake = -not (Test-Path (Join-Path $msysUsrBin "make.exe"))
$needCmp = -not (Test-Path (Join-Path $msysUsrBin "cmp.exe"))
$needNasm = -not (Test-Path (Join-Path $msysUsrBin "nasm.exe")) -and -not (Test-Path (Join-Path $msysRoot "mingw64\bin\nasm.exe")) -and -not (Get-Command nasm.exe -ErrorAction SilentlyContinue)
if (($needMake -or $needCmp -or $needNasm) -and (Test-Path $pacmanExe)) {
	$pkgs = @()
	if ($needMake) { $pkgs += "make" }
	if ($needCmp) { $pkgs += "diffutils" }
	if ($needNasm) { $pkgs += "nasm" }
	Write-Host "[FFmpegStatic] Installing missing MSYS2 build tools: $($pkgs -join ', ')"
	& $pacmanExe -S --noconfirm --needed @pkgs
	if ($LASTEXITCODE -ne 0 -and ($needMake -or $needCmp)) {
		Write-Error "Failed to install required MSYS2 packages ($($pkgs -join ', ')) via pacman."
		exit 1
	}
}

if (-not (Test-Path (Join-Path $msysUsrBin "make.exe"))) {
	Write-Error "MSYS2 make.exe not found in $msysUsrBin"
	exit 1
}

$hasNasm = (Test-Path (Join-Path $msysUsrBin "nasm.exe")) -or (Test-Path (Join-Path $msysRoot "mingw64\bin\nasm.exe")) -or ($null -ne (Get-Command nasm.exe -ErrorAction SilentlyContinue))
$x86AsmFlag = if ($hasNasm) { "" } else { "--disable-x86asm" }
Write-Host "[FFmpegStatic] NASM available: $hasNasm"

# Locate Visual Studio 2022 vcvars64.bat
$vcvars = $null
$vsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vsWhere) {
	$vsPath = & $vsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
	if ($vsPath) {
		$cand = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
		if (Test-Path $cand) { $vcvars = $cand }
	}
}
if (-not $vcvars) {
	foreach ($ed in @("Community", "Professional", "Enterprise", "BuildTools")) {
		$cand = "C:\Program Files\Microsoft Visual Studio\2022\$ed\VC\Auxiliary\Build\vcvars64.bat"
		if (Test-Path $cand) { $vcvars = $cand; break }
	}
}
if (-not $vcvars) {
	Write-Error "Could not locate Visual Studio 2022 vcvars64.bat"
	exit 1
}

New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null

$srcPosix = Convert-ToMsysPath $SourceDir
$bldPosix = Convert-ToMsysPath $BuildDir
$insPosix = Convert-ToMsysPath $InstallDir
$msysBinPosix = Convert-ToMsysPath $msysUsrBin
$mingwBinPosix = Convert-ToMsysPath (Join-Path $msysRoot "mingw64\bin")

# Ensure FFmpeg source tree uses LF line endings (git core.autocrlf=true on Windows writes CRLF to configure/ffbuild/*.sh)
$cfgFile = Join-Path $SourceDir "configure"
if (Test-Path $cfgFile) {
	$headBytes = [System.IO.File]::ReadAllBytes($cfgFile)
	$hasCr = $false
	for ($i = 0; $i -lt [Math]::Min(128, $headBytes.Length); $i++) {
		if ($headBytes[$i] -eq 13) { $hasCr = $true; break }
	}
	if ($hasCr) {
		Write-Host "[FFmpegStatic] Converting FFmpeg source tree from CRLF to LF..."
		if (Test-Path (Join-Path $SourceDir ".git")) {
			& git -C $SourceDir config core.autocrlf false
			& git -C $SourceDir rm --cached -r -q .
			& git -C $SourceDir reset --hard -q
		}
	}

	# Localized Visual Studio (e.g. zh-CN) prefixes cl.exe banner ("用于 x64 的 Microsoft (R) ..."),
	# causing FFmpeg's `grep ^Microsoft` probe to miss MSVC; relax anchor so any VS locale works cleanly.
	$cfgText = [System.IO.File]::ReadAllText($cfgFile)
	if ($cfgText.Contains("grep -q ^Microsoft") -or $cfgText.Contains("grep ^Microsoft")) {
		Write-Host "[FFmpegStatic] Patching configure MSVC banner probe for localized Visual Studio..."
		$cfgText = $cfgText.Replace("grep -q ^Microsoft", "grep -q Microsoft").Replace("grep ^Microsoft", "grep Microsoft")
		$utf8NoBomCfg = New-Object System.Text.UTF8Encoding($false)
		[System.IO.File]::WriteAllText($cfgFile, ($cfgText -replace "`r`n", "`n"), $utf8NoBomCfg)
	}
}

$shContent = @"
#!/usr/bin/env bash
set -euo pipefail

# Put MSVC tools first (ahead of MSYS2 /usr/bin/link.exe), then MSYS2 /usr/bin ahead of Git/Windows
VC_ROOT="`$(/usr/bin/cygpath -u "`$VCToolsInstallDir" | /usr/bin/sed 's:/*`$::')"
MSVC_BIN="`$VC_ROOT/bin/Hostx64/x64"
export PATH="`$MSVC_BIN:/usr/bin:/mingw64/bin:`$PATH"

echo "[FFmpegStatic] MSVC_BIN=`$MSVC_BIN"
echo "[FFmpegStatic] cl=`$(which cl)"
echo "[FFmpegStatic] link=`$(which link)"
echo "[FFmpegStatic] lib=`$(which lib)"
echo "[FFmpegStatic] nasm=`$(which nasm || true)"

# Build in-tree using relative paths and a neutral --prefix so MSVC __FILE__ and
# FFMPEG_CONFIGURATION never embed developer workspace paths into shipped executables.
cd "$srcPosix"
rm -rf config.h config_components.h ffbuild/config.mak ffbuild/config.sh fftmp
mkdir -p fftmp

X86ASM_FLAG="$x86AsmFlag"

/usr/bin/bash ./configure \
	--prefix="/verya-ffmpeg-static" \
	--toolchain=msvc \
	--arch=x86_64 \
	--target-os=win64 \
	--enable-static \
	--disable-shared \
	--disable-programs \
	--disable-doc \
	--disable-debug \
	--disable-autodetect \
	--disable-network \
	--disable-avdevice \
	--disable-avfilter \
	--disable-encoders \
	--disable-muxers \
	--disable-filters \
	--disable-devices \
	--disable-hwaccels \
	--disable-bsfs \
	--disable-protocols \
	--disable-demuxers \
	--disable-decoders \
	--disable-parsers \
	--enable-protocol=file \
	--enable-demuxer=mov,matroska,avi,ogg,mp3,wav,flv,mpegts,mjpeg,image2 \
	--enable-decoder=h264,hevc,vp8,vp9,mpeg4,mjpeg,aac,mp3,opus,vorbis,flac,pcm_s16le,pcm_f32le,pcm_u8,pcm_s24le,pcm_s32le \
	--enable-parser=h264,hevc,vp8,vp9,mpeg4video,mjpeg,aac,mpegaudio,opus,vorbis \
	--enable-swscale \
	--enable-swresample \
	--enable-avformat \
	--enable-avcodec \
	--enable-avutil \
	--extra-cflags="-MD" \
	`$X86ASM_FLAG

JOBS=`$(nproc 2>/dev/null || echo 8)
echo "[FFmpegStatic] Building static FFmpeg with `$JOBS parallel jobs..."
make -j"`$JOBS"
make install prefix="$insPosix" libdir="$insPosix/lib" shlibdir="$insPosix/bin" incdir="$insPosix/include" pkgconfigdir="$insPosix/lib/pkgconfig"
"@

$shPath = Join-Path $BuildDir "run_ffmpeg_build.sh"
$shPosix = Convert-ToMsysPath $shPath
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText($shPath, ($shContent -replace "`r`n", "`n"), $utf8NoBom)

Write-Host "[FFmpegStatic] Running MSVC static FFmpeg build..."
$cmdLine = "call `"$vcvars`" >nul && set `"MSYS2_PATH_TYPE=inherit`" && `"$bashExe`" `"$shPosix`""
& cmd.exe /d /c $cmdLine
if ($LASTEXITCODE -ne 0) {
	Write-Error "FFmpeg static MSVC build failed with exit code $LASTEXITCODE"
	exit $LASTEXITCODE
}

# Normalize MSVC static archives (FFmpeg --toolchain=msvc installs COFF archives as lib*.a)
$libMap = @{
	"libavformat.a"   = "avformat.lib"
	"libavcodec.a"    = "avcodec.lib"
	"libavutil.a"     = "avutil.lib"
	"libswscale.a"    = "swscale.lib"
	"libswresample.a" = "swresample.lib"
}
foreach ($kv in $libMap.GetEnumerator()) {
	$srcA = Join-Path $libDir $kv.Key
	$dstLib = Join-Path $libDir $kv.Value
	if (Test-Path $srcA) {
		Copy-Item -Force -Path $srcA -Destination $dstLib
	}
	if (-not (Test-Path $dstLib) -or (Get-Item $dstLib).Length -lt 1024) {
		Write-Error "Expected static library missing or empty: $dstLib"
		exit 1
	}
}

Write-Host "[FFmpegStatic] Installed static libraries:"
foreach ($lib in $requiredLibs) {
	$fi = Get-Item (Join-Path $libDir $lib)
	Write-Host ("  {0} : {1:N1} MB" -f $fi.Name, ($fi.Length / 1MB))
}

$pcDir = Join-Path $libDir "pkgconfig"
if (Test-Path $pcDir) {
	Write-Host "[FFmpegStatic] pkg-config Libs.private:"
	Select-String -Path (Join-Path $pcDir "*.pc") -Pattern "^Libs\.private:" | ForEach-Object {
		Write-Host ("  " + (Split-Path $_.Path -Leaf) + ": " + $_.Line)
	}
}

[System.IO.File]::WriteAllText($stampFile, $StampContent.Trim() + "`n", $utf8NoBom)
Write-Host "[FFmpegStatic] Static FFmpeg 8.1 build complete."
exit 0
