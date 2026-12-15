param(
    [string]$ProjectDir = "build/ds_proto_project",
    [string]$ExportDir = "dist/DontStarveProto",
    [string]$CliExe = ""
)

if (-not $CliExe) {
    if (Test-Path "build/bin/Release/verya_cli.exe") {
        $CliExe = "build/bin/Release/verya_cli.exe"
    } else {
        $CliExe = "build/bin/Debug/verya_cli.exe"
    }
}

if (Test-Path $ProjectDir) { Remove-Item -Recurse -Force $ProjectDir }
if (Test-Path $ExportDir) { Remove-Item -Recurse -Force $ExportDir }

New-Item -ItemType Directory -Force -Path $ProjectDir | Out-Null
$env:VERYA_DS_EXPORT_DIR = (Resolve-Path ".").Path + "\" + $ExportDir

& $CliExe script $ProjectDir "samples/dont_starve_proto/build_prototype.lua"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Output "Prototype built and exported to $ExportDir"
