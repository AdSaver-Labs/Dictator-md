$ErrorActionPreference='Stop'
$root=Join-Path $env:RUNNER_TEMP ([guid]::NewGuid().ToString())
$install=Join-Path $root 'old'
$payload=Join-Path $root 'payload'
$null=New-Item -ItemType Directory -Path $install,$payload -Force
$oldZip=Join-Path $root 'old.zip'
Invoke-WebRequest https://github.com/AdSaver-Labs/Dictator-md/releases/download/v1.0.39/Dictator-md-windows-preview.zip -OutFile $oldZip -UseBasicParsing
if ((Get-FileHash $oldZip).Hash -ine 'ee5b13f462c1a525d2fece73632621fbc39d786c5265c3840d8f1d5acfeac027'){throw 'Old fixture hash mismatch'}
Expand-Archive $oldZip $install
Copy-Item build/windows/Dictator-md.exe,build/windows/*.dll,apps/windows/resources/Update.ps1 $payload
$exe=Join-Path $install 'Dictator-md.exe'
$oldHash=(Get-FileHash $exe).Hash
function VisibleApp {
    for($i=0;$i -lt 100;$i++){
        $p=Get-Process Dictator-md -ErrorAction SilentlyContinue | Where-Object {$_.Path -eq $exe -and $_.MainWindowHandle -ne 0}
        if($p){return $p};Start-Sleep -Milliseconds 100
    };throw 'No visible application'
}
try {
    foreach($bad in @($true,$false)){
        if($bad){[IO.File]::WriteAllText((Join-Path $payload 'whisper.dll'),'invalid DLL')}else{Copy-Item build/windows/whisper.dll $payload -Force}
        $fixture=Join-Path $root 'candidate.zip';Compress-Archive "$payload/*" $fixture -Force
        $digest=(Get-FileHash $fixture).Hash.ToLowerInvariant()
        # Substitute only release transport and the modal error display; the real
        # installer performs version checks, file replacement, launch and rollback.
        function Invoke-RestMethod { @{tag_name='v1.0.40';assets=@(@{name='Dictator-md-windows-preview.zip';digest="sha256:$digest"})} }
        function Invoke-WebRequest { param($Uri,$OutFile,[switch]$UseBasicParsing) Copy-Item $fixture $OutFile }
        Start-Process $exe
        $old=VisibleApp
        & "$payload/Update.ps1" -AppPid $old.Id -NonInteractive
        $running=VisibleApp
        if($running.Id -eq $old.Id){throw 'Original process was never replaced'}
        $wanted=if($bad){$oldHash}else{(Get-FileHash "$payload/Dictator-md.exe").Hash}
        if((Get-FileHash $exe).Hash -ne $wanted){throw 'Wrong executable after update'}
        if(![DictatorDashboard]::Close($running.Id) -or !$running.WaitForExit(5000)){throw 'Updated or restored app not responsive'}
    }
} finally {
    Get-Process Dictator-md -ErrorAction SilentlyContinue | Where-Object Path -eq $exe | ForEach-Object { $_.Kill(); $_.WaitForExit() }
    Remove-Item $root -Recurse -Force
}
