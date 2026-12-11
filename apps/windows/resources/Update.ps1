param([Parameter(Mandatory)][int]$AppPid,[switch]$NonInteractive)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
if (-not ('DictatorDashboard' -as [type])) {
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class DictatorDashboard {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr FindWindow(string cls,string title);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h,uint msg,IntPtr w,IntPtr l);
    public static bool Close(int processId) {
        var h=FindWindow("DictatorMDWindowsMainWindow",null); uint pid;
        return h!=IntPtr.Zero && GetWindowThreadProcessId(h,out pid)!=0 && pid==processId
            && PostMessage(h,0x10,IntPtr.Zero,IntPtr.Zero);
    }
}
'@
}
$repo = 'https://api.github.com/repos/AdSaver-Labs/Dictator-md/releases/latest'
$name = 'Dictator-md-windows-preview.zip'
$closed = $false
try {
    $app = Get-Process -Id $AppPid
    $exe = $app.Path
    $dir = Split-Path $exe
    $rel = Invoke-RestMethod $repo
    if ($rel.tag_name -notmatch '^v(\d+\.\d+\.\d+)$') { throw 'Unexpected release version.' }
    $version = [version]$Matches[1]
    if ($version -le [version]$app.MainModule.FileVersionInfo.ProductVersion) {
        [void][Windows.Forms.MessageBox]::Show('You already have this release or a newer build.', 'Dictator-md')
        exit
    }
    $asset = @($rel.assets | Where-Object name -eq $name)
    if ($asset.Count -ne 1 -or $asset[0].digest -notmatch '^sha256:[a-f0-9]{64}$') { throw 'No verified Windows asset available.' }
    $work = Join-Path $dir ('.update-' + [guid]::NewGuid())
    $stage = Join-Path $work 'stage'
    $backup = Join-Path $work 'backup'
    $null = New-Item -ItemType Directory -Path $work,$stage,$backup
    $zip = Join-Path $work $name
    Invoke-WebRequest "https://github.com/AdSaver-Labs/Dictator-md/releases/download/v$version/$name" -OutFile $zip -UseBasicParsing
    if ("sha256:$((Get-FileHash $zip).Hash)" -ine $asset[0].digest) { throw 'Checksum mismatch.' }
    Expand-Archive $zip $stage
    $newExe = Join-Path $stage 'Dictator-md.exe'
    if ([version](Get-Item $newExe).VersionInfo.ProductVersion -ne $version) { throw 'Executable version mismatch.' }
    $files = @(Get-ChildItem $stage -File | Where-Object { $_.Name -match '^(Dictator-md\.exe|ggml[-\w]*\.dll|whisper\.dll|Update\.ps1)$' })
    if (!(Test-Path (Join-Path $stage 'whisper.dll'))) { throw 'Incomplete release.' }
    foreach ($f in $files) { $old=Join-Path $dir $f.Name; if(Test-Path $old){Copy-Item $old $backup} }
    if (![DictatorDashboard]::Close($AppPid) -or !$app.WaitForExit(15000)) { throw 'Update cancelled; the running app was not replaced.' }
    $closed = $true
    foreach ($f in $files) { Copy-Item $f.FullName $dir -Force }
    $new = Start-Process $exe -PassThru
    for ($i=0;$i -lt 100;$i++){ Start-Sleep -Milliseconds 100; $new.Refresh(); if($new.HasExited -or $new.MainWindowHandle -ne 0){break} }
    if ($new.HasExited -or $new.MainWindowHandle -eq 0) { throw 'Replacement failed to open.' }
    $closed = $false
} catch {
    $msg=$_.Exception.Message
    if ($closed) {
        if ($new -and !$new.HasExited){$new.Kill(); $new.WaitForExit()}
        foreach($f in $files){$old=Join-Path $backup $f.Name; if(Test-Path $old){Copy-Item $old $dir -Force}else{Remove-Item (Join-Path $dir $f.Name) -ErrorAction SilentlyContinue}}
        Start-Process $exe
        $closed=$false
    }
    if($NonInteractive){Write-Warning $msg}else{[void][Windows.Forms.MessageBox]::Show($msg,'Dictator-md update')}
} finally {
    if($work -and !$closed -and (Test-Path $work)){Remove-Item -LiteralPath $work -Recurse -Force}
}
