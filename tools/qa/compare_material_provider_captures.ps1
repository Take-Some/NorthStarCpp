# Exact CPU comparison of native GPU screenshots captured by both providers.
# Uses source PNG bytes; never replaces missing images with synthetic output.
param(
    [string] $CaptureDir = "out/qa/material_gpu_ab"
)
$ErrorActionPreference = "Stop"
$path = (Resolve-Path -LiteralPath $CaptureDir).Path
$a = Join-Path $path "material_d3d12.png"
$b = Join-Path $path "material_vulkan.png"
if (!(Test-Path $a) -or !(Test-Path $b)) {
    throw "Both D3D12 and Vulkan pixel captures are required"
}
Add-Type -AssemblyName System.Drawing
$source = @'
using System;
using System.Drawing;
public sealed class NorthStarPixelDifference {
    public int width {get;set;}
    public int height {get;set;}
    public double mae_rgb8 {get;set;}
    public double rmse_rgb8 {get;set;}
    public double mean_brightness_d3d12 {get;set;}
    public double mean_brightness_vulkan {get;set;}
    public double changed_pixel_fraction {get;set;}
    public double strong_difference_fraction {get;set;}
    public int max_channel_error {get;set;}
    public static NorthStarPixelDifference Compare(string a, string b) {
        using (var left = new Bitmap(a))
        using (var right = new Bitmap(b)) {
            if (left.Width != right.Width || left.Height != right.Height)
                throw new InvalidOperationException("GPU provider capture dimensions differ");
            var result = new NorthStarPixelDifference();
            result.width = left.Width;
            result.height = left.Height;
            double sumAbsolute=0, sumSquared=0, brightA=0, brightB=0;
            long changed=0, strong=0;
            int largest=0;
            for (int y=0; y<left.Height; ++y)
            for (int x=0; x<left.Width; ++x) {
                Color p=left.GetPixel(x,y), q=right.GetPixel(x,y);
                int r=Math.Abs(p.R-q.R), g=Math.Abs(p.G-q.G), b0=Math.Abs(p.B-q.B);
                sumAbsolute+=r+g+b0;
                sumSquared+=r*r+g*g+b0*b0;
                brightA+=p.R+p.G+p.B;brightB+=q.R+q.G+q.B;
                if (r!=0 || g!=0 || b0!=0)++changed;
                if (r>8 || g>8 || b0>8)++strong;
                largest=Math.Max(largest,Math.Max(r,Math.Max(g,b0)));
            }
            double pixels=(double)left.Width*left.Height;
            result.mae_rgb8=sumAbsolute/(pixels*3);
            result.rmse_rgb8=Math.Sqrt(sumSquared/(pixels*3));
            result.mean_brightness_d3d12=brightA/(pixels*3);
            result.mean_brightness_vulkan=brightB/(pixels*3);
            result.changed_pixel_fraction=changed/pixels;
            result.strong_difference_fraction=strong/pixels;
            result.max_channel_error=largest;
            return result;
        }
    }
}
'@
Add-Type -TypeDefinition $source -ReferencedAssemblies "System.Drawing"
$difference = [NorthStarPixelDifference]::Compare($a,$b)
$d3d = Get-Content -LiteralPath (Join-Path $path "material_d3d12.json") -Raw | ConvertFrom-Json
$vulkan = Get-Content -LiteralPath (Join-Path $path "material_vulkan.json") -Raw | ConvertFrom-Json
if ($d3d.width -ne $difference.width -or $vulkan.width -ne $difference.width -or
    $d3d.height -ne $difference.height -or $vulkan.height -ne $difference.height) {
    throw "GPU capture metadata and PNG resolution differ"
}
$result=[ordered]@{
    format="northstar.material-gpu-ab.v1"
    purpose="One identical scene, material and camera; D3D12 vs Vulkan"
    pixel_metrics=$difference
    d3d12=$d3d
    vulkan=$vulkan
    d3d12_png_sha256=(Get-FileHash -LiteralPath $a -Algorithm SHA256).Hash
    vulkan_png_sha256=(Get-FileHash -LiteralPath $b -Algorithm SHA256).Hash
    caveat="One GPU timestamp sample per provider: do not treat as performance ranking. Pixel RGB8 differences are gamma-encoded, not perceptual SSIM."
}
$report=Join-Path $path "comparison.json"
$result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $report -Encoding UTF8
Write-Output ($result | ConvertTo-Json -Depth 8)
