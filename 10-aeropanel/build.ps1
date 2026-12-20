param([string]$ZigPath = 'zig', [switch]$Tests, [switch]$Preview)
$ErrorActionPreference = 'Stop'
$compiler = (Get-Command $ZigPath -ErrorAction Stop).Source
$build = Join-Path $PSScriptRoot '.build'
New-Item -ItemType Directory -Force $build | Out-Null
$names = @('ZIG_GLOBAL_CACHE_DIR','ZIG_LOCAL_CACHE_DIR','TEMP','TMP')
$saved = @{}
foreach ($name in $names) { $saved[$name] = [Environment]::GetEnvironmentVariable($name,'Process') }
try {
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $build 'cache-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $build 'cache-local'
    $env:TEMP = $build
    $env:TMP = $build
    $apiSource=Join-Path $PSScriptRoot 'src\ApiProbe.cpp'
    $apiOutput=Join-Path $build 'ApiProbe.exe'
    & $compiler c++ $apiSource -o $apiOutput -target x86_64-windows-gnu -Os -s -municode -fno-exceptions -fno-rtti -ladvapi32 -luuid
    if ($LASTEXITCODE -ne 0) { throw "API detector build failed: $LASTEXITCODE" }
    $resource=Join-Path $build 'AeroPanel-resource.obj'
    Push-Location $PSScriptRoot
    try {
        & $compiler rc /:target x86 /fo $resource 'AeroPanel.rc'
        if ($LASTEXITCODE -ne 0) { throw "Resource build failed: $LASTEXITCODE" }
    } finally { Pop-Location }
    $plugin = Join-Path $build 'Plugins'
    New-Item -ItemType Directory -Force $plugin | Out-Null
    & $compiler c++ (Join-Path $PSScriptRoot 'src\AeroResolutionSwitcher.cpp') -shared -o (Join-Path $plugin 'AeroResolutionSwitcher.dll') -target x86-windows-gnu -Os -s -fno-exceptions -fno-rtti -luser32 -lgdi32 -lshell32 -lcomctl32 -lcomdlg32 -lole32 -luuid -ladvapi32
    if ($LASTEXITCODE -ne 0) { throw "Plugin build failed: $LASTEXITCODE" }

    $limFlags=if($Tests){'-DLIMITER_TESTS'}else{'-DLIMITER_RELEASE'}
    $limObj=Join-Path $build 'limiter.obj'
    & $compiler rc /:target x86 /fo $limObj (Join-Path $PSScriptRoot 'src\Limiter.rc')
    if($LASTEXITCODE){throw 'Limiter resource build failed'}
    & $compiler c++ (Join-Path $PSScriptRoot 'src\Limiter.cpp') $limFlags $limObj -shared -o (Join-Path $plugin 'AeroFrameLimiter.dll') -target x86-windows-gnu -Os -s -fno-exceptions -fno-rtti -luser32 -lcomdlg32 -lshell32 -ladvapi32
    if($LASTEXITCODE){throw 'Limiter build failed'}
    foreach($feature in 'AeroFrame','AeroSystemOptimize'){
        $flag=if($feature -eq 'AeroFrame'){'-DFRAME_PLUGIN'}else{'-DSYSTEM_PLUGIN'}
        & $compiler c++ (Join-Path $PSScriptRoot 'src\GameTuning.cpp') $flag -shared -o (Join-Path $plugin "$feature.dll") -target x86-windows-gnu -Os -s -fno-exceptions -fno-rtti -luser32
        if($LASTEXITCODE){throw "$feature build failed"}
    }
    & $compiler c++ (Join-Path $PSScriptRoot 'src\ProcessManager.cpp') -o (Join-Path $plugin 'AeroProcessManager.exe') -target x86_64-windows-gnu -Os -s -municode '-Wl,--subsystem,windows' -luser32 -ladvapi32 -lcomdlg32
    if($LASTEXITCODE){throw 'Process manager build failed'}
    $source = Join-Path $PSScriptRoot 'src\AeroPanel.cpp'
    $output = Join-Path $build 'AeroPanel.exe'
    $link = @('-Wl,--subsystem,windows')
    if ($Tests) {
        $source = Join-Path $PSScriptRoot 'tests\SuiteTests.cpp'
        $output = Join-Path $build 'SuiteTests.exe'
        $link = @()
    }
    if ($Preview) { $link += "-DAEROPANEL_PREVIEW" }
    & $compiler c++ $source $resource -o $output -target x86-windows-gnu -Os -s @link -municode -fno-exceptions -fno-rtti -luser32 -lgdi32 -lpsapi -lshell32 -ldwmapi -lcomctl32 -lcomdlg32 -lole32 -luuid -ladvapi32
    if ($LASTEXITCODE -ne 0) { throw "Build failed: $LASTEXITCODE" }
    if ($Tests) {
        & $output
        if ($LASTEXITCODE -ne 0) { throw "Tests failed: $LASTEXITCODE" }
        $managerTests = Join-Path $build 'ProcessManagerTests.exe'
        & $compiler c++ (Join-Path $PSScriptRoot 'tests\ProcessManagerTests.cpp') -o $managerTests -target x86_64-windows-gnu -std=c++17 -Os -s -municode -luser32 -ladvapi32 -lcomdlg32
        if ($LASTEXITCODE -ne 0) { throw "Process manager tests build failed: $LASTEXITCODE" }
        & $managerTests
        if ($LASTEXITCODE -ne 0) { throw "Process manager tests failed: $LASTEXITCODE" }
    }
    Write-Output "Built: $output"
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name,$saved[$name],'Process') }
}

