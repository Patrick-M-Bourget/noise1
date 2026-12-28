# Keep host identity stable across releases.
plugkit_add_effect(noise1
    PRODUCT_NAME "noise1"
    COMPANY_NAME "Patrick Bourget"
    BUNDLE_ID "com.pbourget.noise1"
    PLUGIN_MANUFACTURER_CODE Pmbg
    PLUGIN_CODE Ns01
    UI_MODULE spectrum
    LTO "${NOISE1_LTO}"
    STRIP "${NOISE1_STRIP}")
