#!/usr/bin/env bash
# Builds the macOS installer (.pkg) from a Release build.
#
#   tools/package-macos.sh <build-dir> <version> [output-dir]
#
# The installer has three components the user can choose from: VST3, AU and
# the standalone app. Without credentials it is unsigned (macOS asks for
# confirmation the first time: right-click > Open). Signing and notarization
# run when these environment variables are set:
#
#   MELISMA_APP_IDENTITY        "Developer ID Application: Name (TEAMID)"
#   MELISMA_INSTALLER_IDENTITY  "Developer ID Installer: Name (TEAMID)"
#   MELISMA_NOTARY_PROFILE      keychain profile created with
#                               `xcrun notarytool store-credentials`
set -euo pipefail

build_dir=${1:?build directory}
version=${2:?version}
out_dir=${3:-dist}
artefacts="$build_dir/plugin/Melisma_artefacts/Release"

for bundle in "VST3/Melisma.vst3" "AU/Melisma.component" "Standalone/Melisma.app"; do
    [ -d "$artefacts/$bundle" ] || { echo "missing $artefacts/$bundle" >&2; exit 1; }
done

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out_dir" "$work/vst3" "$work/au" "$work/app" "$work/pkgs"
cp -R "$artefacts/VST3/Melisma.vst3" "$work/vst3/"
cp -R "$artefacts/AU/Melisma.component" "$work/au/"
cp -R "$artefacts/Standalone/Melisma.app" "$work/app/"

# ---- Code signing (optional) ----
if [ -n "${MELISMA_APP_IDENTITY:-}" ]; then
    for bundle in "$work/vst3/Melisma.vst3" "$work/au/Melisma.component" "$work/app/Melisma.app"; do
        codesign --force --deep --options runtime --timestamp --sign "$MELISMA_APP_IDENTITY" "$bundle"
        codesign --verify --strict "$bundle"
    done
fi

# ---- Component packages ----
pkgbuild --root "$work/vst3" --install-location "/Library/Audio/Plug-Ins/VST3" \
    --identifier io.github.jonontheradio.melisma.vst3 --version "$version" "$work/pkgs/vst3.pkg"
pkgbuild --root "$work/au" --install-location "/Library/Audio/Plug-Ins/Components" \
    --identifier io.github.jonontheradio.melisma.au --version "$version" "$work/pkgs/au.pkg"
pkgbuild --root "$work/app" --install-location "/Applications" \
    --identifier io.github.jonontheradio.melisma.app --version "$version" "$work/pkgs/app.pkg"

# ---- Product with a choice of components ----
cat > "$work/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Melisma $version</title>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <os-version min="11.0"/>
    <choices-outline>
        <line choice="vst3"/>
        <line choice="au"/>
        <line choice="app"/>
    </choices-outline>
    <choice id="vst3" title="VST3 plug-in" description="For Ableton Live and other VST3 hosts.">
        <pkg-ref id="io.github.jonontheradio.melisma.vst3"/>
    </choice>
    <choice id="au" title="Audio Unit plug-in" description="For Logic, GarageBand and other AU hosts.">
        <pkg-ref id="io.github.jonontheradio.melisma.au"/>
    </choice>
    <choice id="app" title="Standalone app" description="Melisma without a DAW (open audio files).">
        <pkg-ref id="io.github.jonontheradio.melisma.app"/>
    </choice>
    <pkg-ref id="io.github.jonontheradio.melisma.vst3">vst3.pkg</pkg-ref>
    <pkg-ref id="io.github.jonontheradio.melisma.au">au.pkg</pkg-ref>
    <pkg-ref id="io.github.jonontheradio.melisma.app">app.pkg</pkg-ref>
</installer-gui-script>
EOF

pkg="$out_dir/Melisma-$version-macOS.pkg"
sign_args=()
if [ -n "${MELISMA_INSTALLER_IDENTITY:-}" ]; then
    sign_args=(--sign "$MELISMA_INSTALLER_IDENTITY" --timestamp)
fi
productbuild --distribution "$work/distribution.xml" --package-path "$work/pkgs" ${sign_args[@]+"${sign_args[@]}"} "$pkg"

# ---- Notarization (optional, needs a signed installer) ----
if [ -n "${MELISMA_NOTARY_PROFILE:-}" ] && [ -n "${MELISMA_INSTALLER_IDENTITY:-}" ]; then
    xcrun notarytool submit "$pkg" --keychain-profile "$MELISMA_NOTARY_PROFILE" --wait
    xcrun stapler staple "$pkg"
fi

# A zip of the bundles too, for manual installs.
mkdir -p "$work/zip/Melisma-$version-macOS"
cp -R "$work/vst3/Melisma.vst3" "$work/au/Melisma.component" "$work/app/Melisma.app" "$work/zip/Melisma-$version-macOS/"
(cd "$work/zip" && ditto -c -k --keepParent "Melisma-$version-macOS" "Melisma-$version-macOS.zip")
mv "$work/zip/Melisma-$version-macOS.zip" "$out_dir/"

echo "Created:"
ls -lh "$out_dir"
