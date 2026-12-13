# Nova island navigation assets

`nova-mark-white.svg` is Nova's own four-pointed star, the vector companion of
the app tile. `nova-mark-white.png` is the same mark lifted out of the
generated master (`packaging/icon-src/nova-icon.png`) at 256 × 256 with a
transparent background, so the island's brand glyph matches the Dock tile
pixel for pixel. Regenerate it with `tools/make_nova_assets.py`.

`tool-clipboard.svg` and `tool-files.svg` are the clipboard and file-staging
navigation drawings inherited from the original project. Their PNGs are
rendered at 128 × 128; inactive variants retain the same artwork with reduced
alpha. No external project assets are used.

Regenerate the tool PNGs with `tools/render-island-tool-icons.mjs` and an
installed `sharp` module (`LUME_SHARP_MODULE` may point to its module
directory). `island_assets.rc` embeds the five PNGs used by the native
navigation.
