param(
    [Parameter(Mandatory)][string]$Before,
    [Parameter(Mandatory)][string]$After,
    [Parameter(Mandatory)][string]$Output,
    [string]$Level = 'local:cortex-vortex',
    [ValidateRange(1,4)][int]$Players = 4,
    [ValidateRange(1,2147483647)][int]$Frames = 1550,
    [ValidateRange(1,2147483647)][int]$Capture = 1500
)
$ErrorActionPreference = 'Stop'
$builds = [ordered]@{before = Get-Item -LiteralPath $Before; after = Get-Item -LiteralPath $After}
foreach ($exe in $builds.Values) {
    if ($exe.DirectoryName -ne $PWD.Path) { throw 'Run from the shared game directory.' }
}
$null = New-Item -ItemType Directory -Path $Output
# Run with pwsh -File so controller settings stay local to the test process.
$env:SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT='0xFFFF/0xFFFF'
$env:SDL_JOYSTICK_HIDAPI='0'
$env:SDL_JOYSTICK_WGI='0'
$env:SDL_JOYSTICK_GAMEINPUT='0'
$env:SDL_JOYSTICK_DIRECTINPUT='0'
$env:SDL_JOYSTICK_RAWINPUT='0'
$env:SDL_XINPUT_ENABLED='0'

foreach ($key in $builds.Keys) {
    $dir = Join-Path $Output $key
    $options = @('--bench-level', $Level, '--bench-frames', "$Frames",
        '--bench-unpaced', '--bench-no-vsync', '--perf-reference', "$Capture",
        '--perf-sample-images', '--bench-redraws', '1', '--tick-trace', "$dir.trace",
        '--perf-dir', $dir)
    if ($Players -gt 1) { $options += "--bench-${Players}p" }
    & $builds[$key].FullName @options > "$dir.log" 2>&1
    if ($LASTEXITCODE -ne 0) { throw "Benchmark failed, see $dir.log" }
    $race = Import-Csv "$dir/frame_times.csv" | Where-Object {
        $_.loading_stage -eq '-1' -and $_.bool_demo_mode -eq '1'
    } | Select-Object -Last 1
    if ($race.num_plyr -ne "$Players") { throw "Unexpected race in $dir" }
}
$differences = foreach ($suffix in '.trace', '/reference.bmp', '/reference.vram', '/sample-01.bmp') {
    $hashes = foreach ($key in $builds.Keys) {
        $path = Join-Path $Output "$key$suffix"
        if (!(Get-Item -LiteralPath $path).Length) { throw "Empty file $path" }
        (Get-FileHash -LiteralPath $path).Hash
    }
    if ($hashes[0] -ne $hashes[1]) { $suffix }
}
if ($differences) { throw "Different outputs for $Level ${Players}P in $Output [$differences]" }
"Identical tick trace, reference, VRAM and redraw for $Level ${Players}P in $Output"
