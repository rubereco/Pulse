# Rebuild the app's multi-resolution Win32 icon from the Pulse mark.
Add-Type -AssemblyName System.Drawing
$ico=[IO.BinaryWriter]::new([IO.File]::Create("$PSScriptRoot\pulse.ico"))
$sizes=16,20,24,32,40,48,64,128,256
$ico.Write([uint16]0);$ico.Write([uint16]1);$ico.Write([uint16]$sizes.Length)
$offset=6+16*$sizes.Length
$images=[Collections.Generic.List[byte[]]]::new()
foreach($size in $sizes){
    $im=[Drawing.Bitmap]::new($size,$size)
    $g=[Drawing.Graphics]::FromImage($im)
    $g.SmoothingMode='AntiAlias'
    $g.ScaleTransform($size/64,$size/64)
    $shape=[Drawing.Drawing2D.GraphicsPath]::new()
    $shape.AddArc(2,2,26,26,180,90);$shape.AddArc(36,2,26,26,270,90)
    $shape.AddArc(36,36,26,26,0,90);$shape.AddArc(2,36,26,26,90,90);$shape.CloseFigure()
    $bg=[Drawing.Drawing2D.LinearGradientBrush]::new([Drawing.Point]::new(0,0),[Drawing.Point]::new(56,60),[Drawing.Color]::FromArgb(45,76,108),[Drawing.Color]::FromArgb(11,17,29))
    $g.FillPath($bg,$shape)
    $pen=[Drawing.Pen]::new([Drawing.Color]::FromArgb(93,255,209),5.5)
    $pen.LineJoin='Round';$pen.StartCap='Round';$pen.EndCap='Round'
    $g.DrawLines($pen,[Drawing.Point[]]@([Drawing.Point]::new(10,33),[Drawing.Point]::new(20,33),[Drawing.Point]::new(26,15),[Drawing.Point]::new(36,49),[Drawing.Point]::new(43,30),[Drawing.Point]::new(54,30)))
    $ms=[IO.MemoryStream]::new();$im.Save($ms,[Drawing.Imaging.ImageFormat]::Png)
    $images.Add($ms.ToArray())
    $ico.Write([byte]($size%256));$ico.Write([byte]($size%256));$ico.Write([uint16]0);$ico.Write([uint16]1);$ico.Write([uint16]32)
    $ico.Write([uint32]$ms.Length);$ico.Write([uint32]$offset);$offset+=$ms.Length
    $ms.Dispose();$g.Dispose();$im.Dispose();$shape.Dispose();$pen.Dispose();$bg.Dispose()
}
foreach($png in $images){$ico.Write($png)}
$ico.Dispose()
