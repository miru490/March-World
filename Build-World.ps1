# Windows x64. This helper uses an installed Unreal Engine and Windows SDK.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string] $Engine,
    [Parameter(Mandatory=$true)][string] $Output,
    [string] $ScratchRoot='',
    [ValidateRange(1,64)][int] $Jobs=4
)
$ErrorActionPreference='Stop'
$engineHome=(Resolve-Path -LiteralPath $Engine).ProviderPath
$batch=Join-Path $engineHome 'Engine\Build\BatchFiles'
$build=Join-Path $batch 'Build.bat'
$uat=Join-Path $batch 'RunUAT.bat'
$original=(Get-Item -LiteralPath $PSScriptRoot).FullName
$archive=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$docs=@('VERSION.txt','LICENSE','ASSETS.md','THIRD_PARTY.md','Notices','PLAY.md','Vehicle.md','MANIFEST-RESOURCES.csv','Controls.svg')
foreach($file in @((Join-Path $original 'WorldUE.uproject'),$build,$uat,(Join-Path $original 'Content\March\MarchFull10.bin'))){
    if(-not (Test-Path -LiteralPath $file -PathType Leaf)){throw "Required input is missing: $file"}
}
if($archive -eq $original -or $archive.StartsWith($original+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Select an output directory outside the project.'}
if(Test-Path -LiteralPath $archive){
    if(-not (Test-Path -LiteralPath $archive -PathType Container) -or (Get-ChildItem -LiteralPath $archive -Force | Select-Object -First 1)){throw 'Choose a new or empty output directory.'}
}else{[void][System.IO.Directory]::CreateDirectory($archive)}
$source=$original
$target=$archive
# The MSVC PCH response-file parser can split a non-ASCII project root.
# Build an isolated snapshot of only the project inputs. Keep it for diagnostics.
$unsafe='[^\x20-\x7e]|[%!&^]'
if($ScratchRoot -or $source -match $unsafe -or $archive -match $unsafe -or $source.Length -gt 115){
    if(-not $ScratchRoot){$ScratchRoot=[System.IO.Path]::GetTempPath()}
    $scratch=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ScratchRoot)
    if($scratch -match $unsafe){throw 'Specify -ScratchRoot with a short writable ASCII path.'}
    $work=Join-Path $scratch ('MW-'+[guid]::NewGuid().ToString('N').Substring(0,12))
    if($work.StartsWith($original+'\',[StringComparison]::OrdinalIgnoreCase) -or $work.StartsWith($archive+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Use a scratch path outside the source and output.'}
    if(Test-Path -LiteralPath $work){throw 'Scratch target already exists.'}
    $source=Join-Path $work 'WorldUE'
    $target=Join-Path $work 'Archive'
    Write-Output "Isolated build: $work"
    [void][System.IO.Directory]::CreateDirectory($source)
    [void][System.IO.Directory]::CreateDirectory($target)
    foreach($name in @('WorldUE.uproject','Source','Config','Content','Samples')){
        $p=Join-Path $original $name
        if((Get-Item -LiteralPath $p).LinkType -or (Get-ChildItem -LiteralPath $p -Recurse -Force | Where-Object LinkType | Select-Object -First 1)){throw "Links in inputs are unsupported: $name"}
        Copy-Item -LiteralPath $p -Destination $source -Recurse -Force
    }
}
$project=Join-Path $source 'WorldUE.uproject'
Push-Location -LiteralPath $source
try{
    & $build WorldUEEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE -NoUBA "-MaxParallelActions=$Jobs"
    if($LASTEXITCODE -ne 0){throw "WorldUEEditor failed ($LASTEXITCODE)"}
    & $uat BuildCookRun "-project=$project" -target=WorldUE -platform=Win64 -clientconfig=Shipping -installed -noP4 -unattended -utf8output -skipbuildeditor -nocompileeditor -build -cook '-AdditionalCookerOptions=-SkipZenStore' -stage -pak -iostore -package -nodebuginfo -archive "-archivedirectory=$target" -WaitForUATMutex "-ubtargs=-WaitMutex -NoUBA -MaxParallelActions=$Jobs"
    if($LASTEXITCODE -ne 0){throw "Packaging failed ($LASTEXITCODE)"}
    # UE may omit its platform subdirectory if a parent is already named Win64 or Windows.
    $roots=@($target,(Join-Path $target 'Windows')) | Where-Object {
        (Test-Path -LiteralPath (Join-Path $_ 'WorldUE.exe') -PathType Leaf) -and
        (Test-Path -LiteralPath (Join-Path $_ 'WorldUE/Binaries/Win64/WorldUE-Win64-Shipping.exe') -PathType Leaf) -and
        (Test-Path -LiteralPath (Join-Path $_ 'WorldUE/Content/Paks/WorldUE-Windows.pak') -PathType Leaf)
    }
    if(@($roots).Count -ne 1){throw 'Missing or ambiguous Windows package. Inspect the UAT archive log.'}
    $dest=@($roots)[0]
    if($target -ne $archive){
        $final=Join-Path $archive 'Windows'
        if(Get-ChildItem -LiteralPath $archive -Force | Select-Object -First 1){throw 'Destination changed during build.'}
        Copy-Item -LiteralPath $dest -Destination $final -Recurse -ErrorAction Stop
        $dest=$final
    }
    $exe=Join-Path $dest 'WorldUE.exe'
    if(-not (Test-Path -LiteralPath $exe -PathType Leaf)){throw 'Windows copy incomplete.'}
    foreach($name in $docs){
        if(Test-Path -LiteralPath (Join-Path $dest $name)){throw "Refusing to overwrite existing item: $name"}
        Copy-Item -LiteralPath (Join-Path $original $name) -Destination $dest -Recurse
    }
    Write-Output "Win64: $exe"
}finally{Pop-Location}
