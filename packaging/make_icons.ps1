# Makes every Nexus icon from packaging/logo.webp (the starry tilted square):
#   windows/nexus.ico     exe, taskbar, title bar and file icon (see-through around the logo)
#   mac/nexus-1024.png    the Mac app icon: the logo on a black rounded square, as macOS expects
#   logo-128.png          drawn inside Nexus (home and starting screens)
# Usage: powershell -ExecutionPolicy Bypass -File make_icons.ps1 [-Preview folder]
param([string]$Preview = "")
Add-Type -AssemblyName PresentationCore
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @"
using System;

public static class LogoMaker {
    public static int W, H;
    public static byte[] Src;  // BGRA
    public static double CX, CY, Half, Cos, Sin, HX, HY, HA;  // outer square and hole

    static int Lum(int x, int y) { int i = (y * W + x) * 4; return Math.Max(Src[i], Math.Max(Src[i + 1], Src[i + 2])); }
    static double Clamp(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

    // The tilted square: its four tips are the extreme bright pixels. Edges are folded onto one direction and averaged.
    public static string FindShape() {
        int minY = H, maxY = -1, minX = W, maxX = -1;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            if (Lum(x, y) <= 40) continue;
            if (y < minY) minY = y; if (y > maxY) maxY = y; if (x < minX) minX = x; if (x > maxX) maxX = x;
        }
        double tx = 0, bx = 0, ly = 0, ry = 0; int nt = 0, nb = 0, nl = 0, nr = 0;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            if (Lum(x, y) <= 40) continue;
            if (y == minY) { tx += x; nt++; } if (y == maxY) { bx += x; nb++; }
            if (x == minX) { ly += y; nl++; } if (x == maxX) { ry += y; nr++; }
        }
        double[] T = { tx / nt, minY }, R = { maxX, ry / nr }, B = { bx / nb, maxY }, L = { minX, ly / nl };
        double sx = (R[0] - T[0]) + (B[1] - R[1]) + (B[0] - L[0]) + (L[1] - T[1]);
        double sy = (R[1] - T[1]) - (B[0] - R[0]) + (B[1] - L[1]) - (L[0] - T[0]);
        double angle = Math.Atan2(sy, sx);
        Cos = Math.Cos(angle); Sin = Math.Sin(angle);
        Half = Math.Sqrt(sx * sx + sy * sy) / 8;
        CX = (T[0] + R[0] + B[0] + L[0]) / 4; CY = (T[1] + R[1] + B[1] + L[1]) / 4;
        return String.Format("outer centre ({0:F1},{1:F1}) side {2:F1} angle {3:F2} deg", CX, CY, Half * 2, angle * 180 / Math.PI);
    }

    static double Local(double px, double py, double cx, double cy) {  // max(|u|,|v|) in the square's own axes
        double dx = px - cx, dy = py - cy;
        return Math.Max(Math.Abs(dx * Cos + dy * Sin), Math.Abs(-dx * Sin + dy * Cos));
    }

    // The hole: the biggest square (same angle) near the middle that is almost all pure black.
    public static string FindHole() {
        double bestA = 0; double sumX = 0, sumY = 0; int n = 0;
        for (int cy = (int)CY - 12; cy <= (int)CY + 12; cy++) for (int cx = (int)CX - 12; cx <= (int)CX + 12; cx++) {
            double lo = 40, hi = 140;
            for (int it = 0; it < 12; it++) {
                double a = (lo + hi) / 2; int bad = 0, all = 0;
                int r = (int)(a * 1.5) + 2;
                for (int y = cy - r; y <= cy + r; y++) for (int x = cx - r; x <= cx + r; x++) {
                    if (Local(x, y, cx, cy) > a - 1.5) continue;
                    all++; if (Lum(x, y) > 3) bad++;
                }
                if (bad <= all / 1000) lo = a; else hi = a;
            }
            if (lo > bestA + 0.25) { bestA = lo; sumX = cx; sumY = cy; n = 1; }
            else if (Math.Abs(lo - bestA) <= 0.25) { sumX += cx; sumY += cy; n++; }
        }
        HX = sumX / n; HY = sumY / n; HA = bestA;
        return String.Format("hole centre ({0:F1},{1:F1}) side {2:F1}", HX, HY, HA * 2);
    }

    // Premultiplied BGRA: the source inside the square, see-through outside it and in the hole, edges anti-aliased.
    public static double[] Masked() {
        double[] o = new double[W * H * 4];
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            double cover = Clamp(Half + 0.75 - Local(x + 0.5, y + 0.5, CX, CY) + 0.5)
                         * (1 - Clamp(HA - Local(x + 0.5, y + 0.5, HX, HY) + 0.5));
            int i = (y * W + x) * 4;
            o[i] = Src[i] * cover; o[i + 1] = Src[i + 1] * cover; o[i + 2] = Src[i + 2] * cover; o[i + 3] = 255 * cover;
        }
        return o;
    }

    // Area-averaged n x n from the square [x0, x0+side) x [y0, y0+side) of a premultiplied image.
    public static double[] Resample(double[] pm, int n, double x0, double y0, double side) {
        double s = side / n; double[] o = new double[n * n * 4];
        for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
            double ax = x0 + i * s, bx = ax + s, ay = y0 + j * s, by = ay + s;
            double b = 0, g = 0, r = 0, a = 0;
            for (int y = (int)Math.Floor(ay); y < (int)Math.Ceiling(by); y++) {
                double wy = Math.Min(y + 1, by) - Math.Max(y, ay); if (wy <= 0 || y < 0 || y >= H) continue;
                for (int x = (int)Math.Floor(ax); x < (int)Math.Ceiling(bx); x++) {
                    double wx = Math.Min(x + 1, bx) - Math.Max(x, ax); if (wx <= 0 || x < 0 || x >= W) continue;
                    double w = wx * wy; int k = (y * W + x) * 4;
                    b += pm[k] * w; g += pm[k + 1] * w; r += pm[k + 2] * w; a += pm[k + 3] * w;
                }
            }
            int q = (j * n + i) * 4; double area = s * s;
            o[q] = b / area; o[q + 1] = g / area; o[q + 2] = r / area; o[q + 3] = a / area;
        }
        return o;
    }

    // The logo at `logo` pixels on a black rounded square, centred in a size x size canvas (Apple's icon grid).
    public static double[] OnPlate(double[] pm, int size, int logo, double x0, double y0, double side) {
        double[] l = Resample(pm, logo, x0, y0, side), o = new double[size * size * 4];
        double plate = size * 824.0 / 1024, radius = plate * 0.2237, c = size / 2.0, off = (size - logo) / 2.0;
        for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
            double qx = Math.Abs(x + 0.5 - c) - (plate / 2 - radius), qy = Math.Abs(y + 0.5 - c) - (plate / 2 - radius);
            double d = Math.Sqrt(Math.Max(qx, 0) * Math.Max(qx, 0) + Math.Max(qy, 0) * Math.Max(qy, 0)) + Math.Min(Math.Max(qx, qy), 0) - radius;
            double pa = Clamp(0.5 - d);
            int lx = x - (int)off, ly = y - (int)off; double b = 0, g = 0, r = 0, a = 0;
            if (lx >= 0 && ly >= 0 && lx < logo && ly < logo) { int k = (ly * logo + lx) * 4; b = l[k]; g = l[k + 1]; r = l[k + 2]; a = l[k + 3] / 255; }
            int q = (y * size + x) * 4;
            o[q] = b; o[q + 1] = g; o[q + 2] = r; o[q + 3] = (a + pa * (1 - a)) * 255;  // the plate is black: it adds no colour
        }
        return o;
    }

    // Premultiplied doubles to straight-alpha BGRA bytes, for System.Drawing.
    public static byte[] Straight(double[] pm) {
        byte[] o = new byte[pm.Length];
        for (int i = 0; i < pm.Length; i += 4) {
            double a = pm[i + 3];
            for (int c = 0; c < 3; c++) o[i + c] = (byte)Math.Round(a > 0.01 ? Math.Min(255, pm[i + c] * 255 / a) : 0);
            o[i + 3] = (byte)Math.Round(Math.Min(255, a));
        }
        return o;
    }

    // Where the square's corners land in an n x n crop, for the outline small icons get.
    public static float[] Corners(int n, double x0, double y0, double side) {
        float[] p = new float[8]; double h = Half + 0.25;
        double[,] k = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
        for (int i = 0; i < 4; i++) {
            double u = k[i, 0] * h, v = k[i, 1] * h;
            double x = CX + u * Cos - v * Sin, y = CY + u * Sin + v * Cos;
            p[i * 2] = (float)((x - x0) * n / side); p[i * 2 + 1] = (float)((y - y0) * n / side);
        }
        return p;
    }
}
"@

$here = $PSScriptRoot
$fs = [IO.File]::OpenRead((Join-Path $here "logo.webp"))
$dec = [System.Windows.Media.Imaging.BitmapDecoder]::Create($fs, [System.Windows.Media.Imaging.BitmapCreateOptions]::PreservePixelFormat, [System.Windows.Media.Imaging.BitmapCacheOption]::OnLoad)
$fs.Close()
$conv = New-Object System.Windows.Media.Imaging.FormatConvertedBitmap($dec.Frames[0], [System.Windows.Media.PixelFormats]::Bgra32, $null, 0)
[LogoMaker]::W = $conv.PixelWidth; [LogoMaker]::H = $conv.PixelHeight
$src = New-Object byte[] ($conv.PixelWidth * $conv.PixelHeight * 4)
$conv.CopyPixels($src, $conv.PixelWidth * 4, 0)
[LogoMaker]::Src = $src
[LogoMaker]::FindShape()
[LogoMaker]::FindHole()
$pm = [LogoMaker]::Masked()

# The crop: the square's bounding box (half * (cos + sin) from the centre) plus a little room.
$extent = [LogoMaker]::Half * ([Math]::Abs([LogoMaker]::Cos) + [Math]::Abs([LogoMaker]::Sin))
$side = $extent * 2 * 1.03
$x0 = [LogoMaker]::CX - $side / 2; $y0 = [LogoMaker]::CY - $side / 2

function New-Bitmap([byte[]]$bgra, [int]$n) {
    $bmp = New-Object System.Drawing.Bitmap $n, $n, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $data = $bmp.LockBits((New-Object System.Drawing.Rectangle 0, 0, $n, $n), [System.Drawing.Imaging.ImageLockMode]::WriteOnly, $bmp.PixelFormat)
    [Runtime.InteropServices.Marshal]::Copy($bgra, 0, $data.Scan0, $bgra.Length)
    $bmp.UnlockBits($data)
    return $bmp
}

function Get-Icon([int]$n) {
    $bmp = New-Bitmap ([LogoMaker]::Straight([LogoMaker]::Resample($pm, $n, $x0, $y0, $side))) $n
    if ($n -le 48) {  # the logo's thin edge line vanishes when this small: draw it again so the shape still reads
        $c = [LogoMaker]::Corners($n, $x0, $y0, $side)
        $pts = [System.Drawing.PointF[]]@(
            (New-Object System.Drawing.PointF $c[0], $c[1]), (New-Object System.Drawing.PointF $c[2], $c[3]),
            (New-Object System.Drawing.PointF $c[4], $c[5]), (New-Object System.Drawing.PointF $c[6], $c[7]))
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $g.DrawPolygon((New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(210, 170, 170, 170)), ([Math]::Max(1.0, $n / 32.0))), $pts)
        $g.Dispose()
    }
    return $bmp
}

function Get-PngBytes($bmp) {
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    return , $ms.ToArray()
}

# nexus.ico, PNG-compressed entries (Windows Vista and later)
$sizes = 16, 20, 24, 32, 40, 48, 64, 256
$pngs = @()
foreach ($n in $sizes) {
    $bmp = Get-Icon $n
    if ($Preview) { $bmp.Save((Join-Path $Preview "icon-$n.png"), [System.Drawing.Imaging.ImageFormat]::Png) }
    $pngs += , (Get-PngBytes $bmp)
    $bmp.Dispose()
}
$ico = Join-Path $here "windows\nexus.ico"
$bw = New-Object System.IO.BinaryWriter ([System.IO.File]::Create($ico))
$bw.Write([UInt16]0); $bw.Write([UInt16]1); $bw.Write([UInt16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $dim = if ($sizes[$i] -ge 256) { 0 } else { $sizes[$i] }
    $bw.Write([Byte]$dim); $bw.Write([Byte]$dim); $bw.Write([Byte]0); $bw.Write([Byte]0)
    $bw.Write([UInt16]1); $bw.Write([UInt16]32)
    $bw.Write([UInt32]$pngs[$i].Length); $bw.Write([UInt32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($p in $pngs) { $bw.Write($p) }
$bw.Close()
"wrote $ico"

$bmp = New-Bitmap ([LogoMaker]::Straight([LogoMaker]::Resample($pm, 128, $x0, $y0, $side))) 128
$bmp.Save((Join-Path $here "logo-128.png"), [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
"wrote logo-128.png"

New-Item -ItemType Directory -Force (Join-Path $here "mac") | Out-Null
$bmp = New-Bitmap ([LogoMaker]::Straight([LogoMaker]::OnPlate($pm, 1024, 660, $x0, $y0, $side))) 1024
$bmp.Save((Join-Path $here "mac\nexus-1024.png"), [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
"wrote mac\nexus-1024.png"
