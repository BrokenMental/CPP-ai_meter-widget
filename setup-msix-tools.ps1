$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$version='10.0.28000.3231'
$packageHash='8A4264AE5B6294FBE74718F954FE276A5EE88C0DF2B2483A6E5F53CE2BE963D0'
$toolHash='82AB8AF0D40180615EC443AD7FA0B04845135E1CF326B26441803BC60686DB37'
$root=Join-Path $PSScriptRoot 'bin\msix-tools'
$dir=Join-Path $root "sdk-$version"
$tool=Join-Path $dir 'bin\10.0.28000.0\x64\makeappx.exe'
if(!(Test-Path -LiteralPath $tool)){
    New-Item -ItemType Directory -Force -Path $root | Out-Null
    $archive=Join-Path $root "microsoft.windows.sdk.buildtools.$version.nupkg"
    if(!(Test-Path -LiteralPath $archive)){
        $uri="https://api.nuget.org/v3-flatcontainer/microsoft.windows.sdk.buildtools/$version/microsoft.windows.sdk.buildtools.$version.nupkg"
        Invoke-WebRequest -Uri $uri -OutFile $archive -UseBasicParsing
    }
    if((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $packageHash){throw 'Windows SDK Build Tools package hash mismatch'}
    if(Test-Path -LiteralPath $dir){throw "Incomplete SDK extraction: $dir"}
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::ExtractToDirectory($archive,$dir)
}
if((Get-FileHash -LiteralPath $tool -Algorithm SHA256).Hash -ne $toolHash){throw 'MakeAppx hash mismatch'}
$signature=Get-AuthenticodeSignature -LiteralPath $tool
if($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notlike 'CN=Microsoft Corporation,*'){throw 'MakeAppx Microsoft signature verification failed'}
Write-Output $tool
