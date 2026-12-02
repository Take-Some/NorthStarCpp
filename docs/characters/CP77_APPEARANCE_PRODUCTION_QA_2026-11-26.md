# CP77 Appearance QA — 2026-11-26

Original game remains read-only; staged assets stay under `C:\Users\Kayla\Documents\NorthStar\TMP\CP77WardrobeRegistry`.

**PASS:** 26/26 imported native YDD items, 9 hairstyles, 17 clothing items/variants; 85 total wardrobe entries. Three separate original RED4-backed hair cap materials (Mohawk, male/female Afrohawk). Actual native XPBD tests for two hairstyles and two garments, with boots/pants rigid. D3D12 captured walking/running GPU tests passed with female Buns, male Mohawk, female Green T-shirt and male Black Fleece. Camera-to-head D3D12 captured 10 gaze frames. 653/653 source dependencies, seven MLMask sets (92 PNG slices), nine garment MLSetup/MLMask checks (117 per-mesh layer matches).

**Not verified:** full interactive Player FPS/TPP, all-layer RED4 GPU blending and microblends, visual body/cloth clipping across animated poses, anisotropic hair parity. Full wardrobe native smoke timed out after 95 seconds; do not count as PASS. Original UV scale 0 in one source layer requires an explicit policy. `Outerwear` is mapped to `UpperBody` for QA, not a separate runtime layer. New items remain `candidate=true` and `nativeVisualAccepted=false`. No git commit/push/deployment.
