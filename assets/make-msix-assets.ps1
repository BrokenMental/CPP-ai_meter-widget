$ErrorActionPreference='Stop'
Add-Type -AssemblyName PresentationCore
$icon=Join-Path $PSScriptRoot 'AiMeterWidget.ico'
$target=Join-Path $PSScriptRoot 'msix'
New-Item -ItemType Directory -Force -Path $target | Out-Null
$decoder=[System.Windows.Media.Imaging.BitmapDecoder]::Create((New-Object Uri($icon)),[System.Windows.Media.Imaging.BitmapCreateOptions]::None,[System.Windows.Media.Imaging.BitmapCacheOption]::OnLoad)
$source=$decoder.Frames | Sort-Object PixelWidth -Descending | Select-Object -First 1
foreach($size in @(44,150)){
    $scale=$size/$source.PixelWidth
    $bitmap=New-Object System.Windows.Media.Imaging.TransformedBitmap($source,(New-Object System.Windows.Media.ScaleTransform($scale,$scale)))
    $encoder=New-Object System.Windows.Media.Imaging.PngBitmapEncoder
    $encoder.Frames.Add([System.Windows.Media.Imaging.BitmapFrame]::Create($bitmap))
    $path=Join-Path $target "AiMeterWidget-$size.png"
    $stream=[IO.File]::Create($path)
    try{$encoder.Save($stream)}finally{$stream.Dispose()}
}
