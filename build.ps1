# Build and verify the Content Manager ZIP with LLVM-MinGW and Python 3.
[CmdletBinding()]
param([string]$Compiler='clang++.exe',[switch]$SkipTests)
$ErrorActionPreference='Stop'
Set-Location -LiteralPath $PSScriptRoot
$build=Join-Path $PSScriptRoot 'build'
$probe=Join-Path $build 'probe'
function Invoke-CheckedTool([string]$Program,[string[]]$Options) {
    & $Program @Options
    if($LASTEXITCODE -ne 0){throw "$Program failed with exit code $LASTEXITCODE."}
}
New-Item -ItemType Directory -Force -Path $probe | Out-Null
Invoke-CheckedTool 'python.exe' @('tools\compile_shaders.py')
$cc=(Get-Command -Name $Compiler -ErrorAction Stop).Source
# Bind the three factories to the system library at link time. This avoids
# resolving the game's own DXGI module when CSP initialises Direct3D.
$dlltool=Join-Path (Split-Path $cc) 'llvm-dlltool.exe'
$sys=Join-Path ([Environment]::SystemDirectory) 'dxgi.dll'
$token=$sys.Replace('\','_').Replace(':','_')
@('EXPORTS','CreateDXGIFactory','CreateDXGIFactory1','CreateDXGIFactory2') | Set-Content -Encoding ascii -LiteralPath 'build\system.def'
Invoke-CheckedTool $dlltool @('-m','i386:x86-64','-D',$token,'-d','build\system.def','-l','build\system.a')
# llvm-dlltool drops directories in -D. Supply the absolute import name
# in the generated COFF archive before linking, preserving its record sizes.
$latin=[Text.Encoding]::GetEncoding(28591)
$lib=Join-Path $build 'system.a'
$text=$latin.GetString([IO.File]::ReadAllBytes($lib))
if(!$text.Contains($token+[char]0)){throw 'Unexpected import archive format.'}
[IO.File]::WriteAllBytes($lib,$latin.GetBytes($text.Replace(($token+[char]0),($sys+[char]0))))
$flags=@('-std=c++20','-O2','-Wall','-Wextra','-Wno-missing-field-initializers','-static','-fno-rtti','-DNDEBUG','-Isrc','-Ibuild','-Wl,--nxcompat','-Wl,--dynamicbase','-Wl,--high-entropy-va','-Wl,--no-insert-timestamp','-Wl,--gc-sections','-s')
$libs=@('-ld3d11','-luser32','-ldxguid','-luuid')
Invoke-CheckedTool $cc ($flags+@('-shared','src\dxgi.cpp','src\system_exports.S','src\dxgi.def','build\system.a','-o','build\probe\dxgi.dll')+$libs)
if(-not $SkipTests){
    Invoke-CheckedTool $cc ($flags+@('tests\gpu.cpp','-o','build\SlipstreamGPU.exe','-ldxgi')+$libs)
    Invoke-CheckedTool $cc ($flags+@('tests\probe.cpp','-o','build\probe\SlipstreamProbe.exe','-ldxgi')+$libs)
    Invoke-CheckedTool "$build\SlipstreamGPU.exe" @()
    # Test both DXGI hosts against a temporary extraction of the actual ZIP.
    Invoke-CheckedTool 'python.exe' @('tools\package_zip.py','--test-probes')
} else {
    Invoke-CheckedTool 'python.exe' @('tools\package_zip.py')
}
