# Ramosus / refractive branch

## Production artwork

- `RamosusMaterial.svg`: original, editable vector master authored for Ramosus.
  A single branching ribbon with transparent-looking pale faces, narrow dark
  reflections and cyan/champagne/pink edge dispersion. The silhouette carries
  the identity without animation or color.
- `RamosusMaterial.png`: 1024 px raster master, rendered from that SVG.
- `RamosusMaterial.icns`: macOS 16–1024 px icon family, including Retina sizes.
- `RamosusMaterial.car`: macOS compiled AppIcon catalog.
- `branch-mark.svg`: original monochrome companion for single-color contexts.

Rebuild: `mac/build-icon.sh material/RamosusMaterial` (librsvg and Xcode).
The app branding script selects this family; neither `mac/assets/AppIcon.*`
(the Mori originals) nor `mac/assets/Ramosus.*` (the earlier Ramosus family)
is overwritten. Bundle identifier, signing identity and profile location are
unchanged.

## Exploration, not shipped in the application

`Ramosus-sculpture-master.webp` is a generated exploration produced with the
image tool (`openrouter/recraft/recraft-v4.1-flash-v2`). It was reviewed and
rejected as the production icon because the opaque metallic treatment was too
heavy relative to the user's transparent-glass reference. It is retained for
provenance; `brand-app.sh` does not package it. No third-party source code or
reference-image pixels are embedded in the production artwork. Original
vector artwork is distributed under the repository's license. Generated
exploration has tool-provider provenance, not a claim of hand-authored source.

The supplied references are visual direction only and are not redistributed.
No paid video generation was submitted, and no API key was read.
