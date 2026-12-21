# Shields in the page

The part of Ramosus Shields (docs/ramosus/SHIELDS_PLAN.md) that is shared by
the browser and the renderer: the per-frame mojo interface (mojom/) and the
renderer's frame observer (renderer/). mac/build.sh links this folder into the
tree at //components/ramosus_shields; mac/patches/after-linux/0025 creates the
observer for every frame.
