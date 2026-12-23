# Run from an x64 developer PowerShell for Visual Studio.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string] $BuildRoot,
    [ValidateRange(1,128)][int] $Jobs = 8,
    [switch] $WithPackages
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$root = (New-Item -ItemType Directory -Path $BuildRoot -Force).FullName
# The generated lit.site.cfg.py embeds Python3_EXECUTABLE as a string literal.
$python = (Get-Command python.exe).Source.Replace('\', '/')
$tools = (Join-Path $root '.tools\Scripts\python.exe').Replace('\', '/')
$hostCompiler = (Join-Path $root 'host\bin\clang-cl.exe').Replace('\', '/')
$build = Join-Path $root b
$runtime = Join-Path $root runtime
$sdk = (Join-Path $root sdk).Replace('\', '/')

function Invoke-Checked([string] $Program, [string[]] $Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed ($LASTEXITCODE)" }
}

if (!$env:VCToolsInstallDir -or $env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
    throw 'Use the x64 Visual Studio developer PowerShell with the Windows SDK.'
}

# The upstream binary is only a bootstrap compiler. Never install it as scpp.
if (!(Test-Path -LiteralPath $hostCompiler)) {
    $zip = Join-Path $root 'safe-cxx-windows-x64.zip'
    $url = 'https://github.com/safe-c-project/safe-c/releases/download/safe-c-v0.5.27/safe-cxx-windows-x64.zip'
    Invoke-Checked curl.exe @('-fSL', '--retry', '3', $url, '-o', $zip)
    if ((Get-FileHash $zip).Hash -ne 'f6f8067e3e0ef657d37d45fa67c8f40b94740039f793918c3f15919b0bd80903') {
        throw 'Unexpected bootstrap SHA-256'
    }
    $hostDir = (New-Item -Type Directory -Path "$root\host" -Force).FullName
    Invoke-Checked tar.exe @('-xf', $zip, '-C', $hostDir, 'bin/clang.exe', 'lib')
    Copy-Item "$hostDir\bin\clang.exe" $hostCompiler
}
if (!(Test-Path -LiteralPath $tools)) {
    Invoke-Checked $python @('-m', 'venv', "$root\.tools")
}
Invoke-Checked $tools @('-m','pip','install','--only-binary=:all:','pyinstaller==6.17.0')

$common = @('-G','Ninja','-DCMAKE_BUILD_TYPE=Release',
    '-DCMAKE_TRY_COMPILE_CONFIGURATION=Release',
    "-DCMAKE_C_COMPILER=$hostCompiler", "-DCMAKE_CXX_COMPILER=$hostCompiler",
    "-DPython3_EXECUTABLE=$python")
Invoke-Checked cmake (@('-S', "$repo\runtimes", '-B', $runtime) + $common + @(
    '-DLLVM_ENABLE_RUNTIMES=libcxx','-DLLVM_ENABLE_PER_TARGET_RUNTIME_DIR=OFF',
    '-DLIBCXX_CXX_ABI=vcruntime','-DLIBCXX_INCLUDE_TESTS=OFF',
    '-DLIBCXX_ENABLE_SHARED=OFF','-DLIBCXX_ENABLE_STATIC=ON',
    '-DLIBCXX_HARDENING_MODE=fast','-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL',
    "-DCMAKE_INSTALL_PREFIX=$sdk"))
Invoke-Checked ninja @('-C',$runtime,"-j$Jobs",'cxx_static','cxx_experimental','generate-cxx-headers')
foreach ($component in 'cxx','cxx-headers','cxx-modules') {
    Invoke-Checked cmake @('--install',$runtime,'--component',$component)
}

Invoke-Checked cmake (@('-S', "$repo\llvm", '-B', $build) + $common + @(
    '-DLLVM_ENABLE_PROJECTS=clang;lld','-DCLANG_ENABLE_CIR=ON',
    '-DLLVM_TARGETS_TO_BUILD=X86','-DLLVM_ENABLE_ASSERTIONS=OFF',
    '-DLLVM_ENABLE_ZLIB=OFF','-DLLVM_ENABLE_ZSTD=OFF','-DLLVM_ENABLE_LIBXML2=OFF',
    '-DLLVM_ENABLE_BINDINGS=OFF','-DLLVM_INCLUDE_BENCHMARKS=OFF','-DLLVM_INCLUDE_EXAMPLES=OFF',
    '-DCLANG_ENABLE_STATIC_ANALYZER=OFF','-DCLANG_ENABLE_OBJC_REWRITER=OFF','-DLLVM_ENABLE_WARNINGS=OFF',
    '-DLLVM_PARALLEL_LINK_JOBS=1','-DLLVM_APPEND_VC_REV=OFF',
    "-DSCPP_SAFE_C_SDK=$sdk", "-DSCPP_PACKAGER_PYTHON=$tools"))
Invoke-Checked ninja @('-C',$build,"-j$Jobs",'llvm-config','FileCheck','not','count','split-file','opt','check-scpp')
$tests = (Get-ChildItem "$repo\clang\test\*\safe-cxx-*.cpp" -File).FullName
if (!$tests) { throw 'No Safe C++ tests found.' }
Invoke-Checked $python (@("$build\bin\llvm-lit.py", '-sv', '--show-unsupported',
    '--param', "scpp_windows_sdk=$build\scpp", '-j', "$Jobs") + $tests)
if ($WithPackages) {
    Invoke-Checked $python @("$repo\scpp\tests\cli.py", "$build\scpp\bin\scpp.exe", '--packages')
}
Write-Host "Windows tools: $build\scpp\bin"
