# AI Meter Widget mark10
$ErrorActionPreference='Stop'
Add-Type -AssemblyName PresentationCore,PresentationFramework
$meter='M 6,55 V 44 H 9 L 11.5,49 L 14,44 H 17 V 55 H 14.3 V 48.5 L 12,53 H 11 L 8.7,48.5 V 55 Z
M 19,44 H 27 V 46.5 H 22 V 48.4 H 26.4 V 50.6 H 22 V 52.5 H 27 V 55 H 19 Z
M 28.5,44 H 38 V 46.7 H 34.75 V 55 H 31.75 V 46.7 H 28.5 Z
M 39.5,44 H 47.5 V 46.5 H 42.5 V 48.4 H 47 V 50.6 H 42.5 V 52.5 H 47.5 V 55 H 39.5 Z
M 49.5,55 V 44 H 54 Q 59,44 59,47.8 Q 59,50 56.8,51 L 59.5,55 H 56 L 53.8,51.5 H 52.4 V 55 Z
M 52.4,46.4 V 49.2 H 54 Q 56,49.2 56,47.8 Q 56,46.4 54,46.4 Z'
$body=@'
  <Rectangle Width="64" Height="64" RadiusX="13" RadiusY="13" Fill="#1D193C" Stroke="#574F89"/>
  <Canvas><Canvas.RenderTransform><MatrixTransform Matrix="0.782,0,0,0.782,3.232,6.976"/></Canvas.RenderTransform>
  <Path Data="M 4,52 L 13.5,12 H 23 L 32,52 H 24.5 L 23,44 H 13 L 11.5,52 Z M 14.4,37 H 21.6 L 18,19 Z" Fill="#F9F9FF"/>
  <Path Data="M 35,12 H 44 V 20 H 35 Z" Fill="#7560CB"/>
  <Path Data="M 35,22.67 H 44 V 30.67 H 35 Z" Fill="#9478F9"/>
  <Path Data="M 35,33.33 H 44 V 41.33 H 35 Z" Fill="#B39BFF"/>
  <Path Data="M 35,44 H 44 V 52 H 35 Z" Fill="#D3C5FF"/>
  </Canvas>
'@
$sizes=16,20,24,28,32,40,48,64,96,128,256
$frames=foreach($n in $sizes){
    $color='#211B48'
    $letters=$meter.Split([char]10)
    $letters[4]+=$letters[5]
    $center=55.5
    $word='<Path Data="M 43,0 H 51 Q 64,0 64,13 V 51 Q 64,64 51,64 H 43 Z"><Path.Fill><LinearGradientBrush StartPoint="0,0" EndPoint="0,1"><GradientStop Offset="0" Color="#E4DEFF"/><GradientStop Offset="1" Color="#AE95FF"/></LinearGradientBrush></Path.Fill></Path>'
    for($j=0;$j -lt 13;$j++){
        if($n -le 24 -and $j%3){continue}
        $yy=8+$j*4
        $w=if($j%3){2}else{4}
        $word+="<Path Data='M 43,$yy h $w' Stroke='#52428B' StrokeThickness='1.25'/>"
    }
    if($n -ge 28){$word+='<Path Data="M 42,24 L 48,28 L 42,32 Z" Fill="#201942"/>'}
    $band=$word
    $word=''
    for($k=0;$k -lt 5;$k++){
        $x=$center+0.90*49.5
        $y=32-0.80*32.75+($k-2)*1.28
        $word+="<Path Data='$($letters[$k])' Fill='$color'><Path.RenderTransform><MatrixTransform Matrix='0,0.80,-0.90,0,$x,$y'/></Path.RenderTransform></Path>"
    }
    if($n -in 24,28,32){
        $rows='1010111011101110110','1110100001001000101','1110110001001100110','1010100001001000101','1010111001001110101'
        $path=''
        for($y=0;$y -lt 5;$y++){
            for($x=0;$x -lt 19;$x++){
                $xx=[Math]::Floor($n*$center/64)+2-$y
                $yy=[Math]::Floor(($n-19)/2)+$x
                if($rows[$y][$x] -eq '1'){$path+="M $xx,$yy h 1 v 1 h -1 Z "}
            }
        }
        if($path){$word="<Path Data='$path' Fill='$color'><Path.RenderTransform><ScaleTransform ScaleX='$(64/$n)' ScaleY='$(64/$n)'/></Path.RenderTransform></Path>"}
    }
    $art=[Windows.Markup.XamlReader]::Parse("<Canvas xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' Width='64' Height='64'>"+$body+$band+$word+'</Canvas>')
    $size=[Windows.Size]::new(64,64)
    $art.Measure($size)
    $art.Arrange([Windows.Rect]::new($size))
    $art.UpdateLayout()
    $image=[Windows.Media.Imaging.RenderTargetBitmap]::new($n,$n,96*$n/64,96*$n/64,[Windows.Media.PixelFormats]::Pbgra32)
    $image.Render($art)
    $encoder=[Windows.Media.Imaging.PngBitmapEncoder]::new()
    $encoder.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($image))
    $stream=[IO.MemoryStream]::new()
    $encoder.Save($stream)
    ,$stream.ToArray()
    $stream.Dispose()
}
# ICO directory followed by one RGBA PNG per scale.
$file=[IO.BinaryWriter]::new([IO.File]::Create("$PSScriptRoot\AiMeterWidget.ico"))
try {
    $file.Write([uint16]0)
    $file.Write([uint16]1)
    $file.Write([uint16]$sizes.Count)
    $offset=6+16*$sizes.Count
    for($i=0;$i -lt $sizes.Count;$i++){
        $side=[byte]($sizes[$i]%256)
        $file.Write([byte[]]($side,$side,0,0))
        $file.Write([uint16]1)
        $file.Write([uint16]32)
        $file.Write([uint32]$frames[$i].Length)
        $file.Write([uint32]$offset)
        $offset+=$frames[$i].Length
    }
    foreach($frame in $frames){$file.Write([byte[]]$frame)}
} finally {$file.Dispose()}
