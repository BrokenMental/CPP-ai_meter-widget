param(
    [Parameter(Mandatory=$true)][string]$IdentityName,
    [Parameter(Mandatory=$true)][string]$Publisher,
    [Parameter(Mandatory=$true)][string]$PublisherDisplayName,
    [Parameter(Mandatory=$true)][string]$Version,
    [string]$OutDir='bin',
    [string]$MakeAppxPath=''
)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
if($IdentityName -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{2,49}$'){throw 'Invalid MSIX identity name'}
if($Version -notmatch '^\d+\.\d+\.\d+\.\d+$'){throw 'MSIX version must contain four numeric components'}
if(!$Publisher.StartsWith('CN=')){throw 'Publisher must be the exact Partner Center publisher distinguished name'}
if([string]::IsNullOrWhiteSpace($PublisherDisplayName)){throw 'Publisher display name is required'}

$inputDir=(Resolve-Path -LiteralPath $OutDir).Path
$layout=Join-Path $inputDir 'msix-layout'
New-Item -ItemType Directory -Force -Path $layout | Out-Null
$files=@('AiMeterWidget.exe','AiMeterWidget.Forms.exe','claude-status.ps1','codex-terminal.ps1')
foreach($name in $files){
    $source=Join-Path $inputDir $name
    if(!(Test-Path -LiteralPath $source -PathType Leaf)){throw "Missing MSIX file: $source"}
    Copy-Item -LiteralPath $source -Destination (Join-Path $layout $name) -Force
}
$assets=Join-Path $layout 'Assets'
New-Item -ItemType Directory -Force -Path $assets | Out-Null
foreach($size in @(44,150)){
    $name="AiMeterWidget-$size.png"
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot "assets\msix\$name") -Destination (Join-Path $assets $name) -Force
}
$escape=[Security.SecurityElement]
$nameXml=$escape::Escape($IdentityName)
$publisherXml=$escape::Escape($Publisher)
$publisherDisplayXml=$escape::Escape($PublisherDisplayName)
$versionXml=$escape::Escape($Version)
$manifest=@"
<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10"
 xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10"
 xmlns:uap3="http://schemas.microsoft.com/appx/manifest/uap/windows10/3"
 xmlns:uap10="http://schemas.microsoft.com/appx/manifest/uap/windows10/10"
 xmlns:desktop="http://schemas.microsoft.com/appx/manifest/desktop/windows10"
 xmlns:rescap="http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities"
 IgnorableNamespaces="uap uap3 uap10 desktop rescap">
 <Identity Name="$nameXml" Version="$versionXml" Publisher="$publisherXml" ProcessorArchitecture="x64" />
 <Properties>
  <DisplayName>AI Meter Widget</DisplayName>
  <PublisherDisplayName>$publisherDisplayXml</PublisherDisplayName>
  <Description>AI usage and task status widget</Description>
  <Logo>Assets\AiMeterWidget-150.png</Logo>
 </Properties>
 <Resources><Resource Language="ko-KR" /></Resources>
 <Dependencies><TargetDeviceFamily Name="Windows.Desktop" MinVersion="10.0.19041.0" MaxVersionTested="10.0.26100.0" /></Dependencies>
 <Capabilities><rescap:Capability Name="runFullTrust" /></Capabilities>
 <Applications>
  <Application Id="Widget" Executable="AiMeterWidget.exe" uap10:RuntimeBehavior="packagedClassicApp" uap10:TrustLevel="mediumIL">
   <uap:VisualElements DisplayName="AI Meter Widget" Description="AI usage and task status widget" BackgroundColor="#1D193C" Square150x150Logo="Assets\AiMeterWidget-150.png" Square44x44Logo="Assets\AiMeterWidget-44.png" />
  </Application>
  <Application Id="AlertHook" Executable="AiMeterWidget.Forms.exe" uap10:RuntimeBehavior="packagedClassicApp" uap10:TrustLevel="mediumIL">
   <uap:VisualElements DisplayName="AI Meter Widget Alerts" Description="AI task alert helper" BackgroundColor="#1D193C" Square150x150Logo="Assets\AiMeterWidget-150.png" Square44x44Logo="Assets\AiMeterWidget-44.png" AppListEntry="none" />
   <Extensions>
    <uap3:Extension Category="windows.appExecutionAlias" Executable="AiMeterWidget.Forms.exe" EntryPoint="Windows.FullTrustApplication">
     <uap3:AppExecutionAlias><desktop:ExecutionAlias Alias="AiMeterWidgetHook.exe" /></uap3:AppExecutionAlias>
    </uap3:Extension>
   </Extensions>
  </Application>
 </Applications>
</Package>
"@
$manifestPath=Join-Path $layout 'AppxManifest.xml'
[IO.File]::WriteAllText($manifestPath,$manifest,(New-Object Text.UTF8Encoding($false)))
$xml=New-Object Xml.XmlDocument
$xml.Load($manifestPath)
$allowed=@('AiMeterWidget.exe','AiMeterWidget.Forms.exe','claude-status.ps1','codex-terminal.ps1','AppxManifest.xml','Assets\AiMeterWidget-44.png','Assets\AiMeterWidget-150.png')
$actual=Get-ChildItem -LiteralPath $layout -File -Recurse | ForEach-Object {$_.FullName.Substring($layout.Length+1)}
foreach($path in $actual){if($path -notin $allowed){throw "Unexpected MSIX layout file: $path"}}
if($actual.Count -ne $allowed.Count){throw 'Incomplete MSIX layout'}
if(!$MakeAppxPath){$MakeAppxPath=& (Join-Path $PSScriptRoot 'setup-msix-tools.ps1')}
if(!(Test-Path -LiteralPath $MakeAppxPath -PathType Leaf)){throw "MakeAppx missing: $MakeAppxPath"}
$toolSignature=Get-AuthenticodeSignature -LiteralPath $MakeAppxPath
if($toolSignature.Status -ne 'Valid' -or $toolSignature.SignerCertificate.Subject -notlike 'CN=Microsoft Corporation,*'){throw 'MakeAppx Microsoft signature verification failed'}
$target=Join-Path $inputDir 'AiMeterWidget-win-x64.msix'
& $MakeAppxPath pack /d $layout /p $target /o
if($LASTEXITCODE){throw "MakeAppx failed: $LASTEXITCODE"}
Get-FileHash -LiteralPath $target -Algorithm SHA256
