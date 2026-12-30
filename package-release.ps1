param([string]$OutDir='bin')
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot

$output=(Resolve-Path -LiteralPath $OutDir).Path
$buildDir=Join-Path $output 'build'
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
$files=@(
    (Join-Path $output 'AiMeterWidget.exe'),
    (Join-Path $output 'AiMeterWidget.Forms.exe'),
    (Join-Path $output 'claude-status.ps1'),
    (Join-Path $output 'codex-terminal.ps1')
)
$signer=$null
foreach($file in $files){
    if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing release file: $file"}
    $signature=Get-AuthenticodeSignature -LiteralPath $file
    if($signature.Status -ne 'Valid' -or !$signature.SignerCertificate){throw "Invalid release signature: $file ($($signature.Status))"}
    if(!$signature.TimeStamperCertificate){throw "Missing release timestamp: $file"}
    if($null -eq $signer){$signer=$signature.SignerCertificate.Thumbprint}
    elseif($signature.SignerCertificate.Thumbprint -ne $signer){throw "Release signer mismatch: $file"}
}

$target=Join-Path $output 'AiMeterWidget-win-x64.zip'
$zip=Join-Path $buildDir 'package.zip'
Compress-Archive -LiteralPath $files -DestinationPath $zip -Force
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive=[IO.Compression.ZipFile]::OpenRead($zip)
try{
    if($archive.Entries.Count -ne $files.Count){throw 'Unexpected ZIP contents'}
    foreach($file in $files){
        $entry=$archive.GetEntry((Split-Path $file -Leaf))
        if(!$entry){throw "Missing ZIP entry: $file"}
        $stream=$entry.Open()
        try{
            if((Get-FileHash -InputStream $stream).Hash -ne (Get-FileHash -LiteralPath $file).Hash){throw "ZIP verification failed for $file"}
        }finally{$stream.Dispose()}
    }
}finally{$archive.Dispose()}
if(Test-Path -LiteralPath $target){
    $backup=Join-Path $buildDir 'previous.zip'
    [IO.File]::Replace($zip,$target,$backup)
}else{[IO.File]::Move($zip,$target)}
Get-FileHash -LiteralPath $target -Algorithm SHA256
