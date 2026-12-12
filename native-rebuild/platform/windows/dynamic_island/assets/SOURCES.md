# Lume island navigation assets

`lume-mark-white.svg` retains this repository's existing Lume brand mark from
`packaging/lume.ico`, with the dark tile and excess framing removed. Its
transparent white PNG is rendered at 256 × 256 for native navigation.

`tool-clipboard.svg` and `tool-files.svg` are Lume's clipboard and file-staging
navigation drawings. Their PNGs are rendered at 128 × 128; inactive variants
retain the same artwork with reduced alpha. No external project assets are used.

Regenerate the PNGs with `tools/render-island-tool-icons.mjs` and an installed
`sharp` module (`LUME_SHARP_MODULE` may point to its module directory).
`island_assets.rc` embeds the five PNGs used by the native navigation.
