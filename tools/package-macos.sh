#!/usr/bin/env bash
# Builds the macOS installer (.pkg) from a Release build.
#
#   tools/package-macos.sh <build-dir> <version> [output-dir]
#
# The installer has three components the user can choose from: VST3, AU and
# the standalone app. Without credentials it is unsigned (macOS asks for
# confirmation the first time) and the bundles get an ad-hoc signature, which
# hosts such as Ableton Live need to load them. Signing and notarization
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

# ---- Code signing ----
# Always sign again here: the build adds moduleinfo.json to the VST3 after signing
# it, which breaks its seal, and Live refuses a bundle with a broken seal.
bundles=("$work/vst3/Melisma.vst3" "$work/au/Melisma.component" "$work/app/Melisma.app")
for bundle in "${bundles[@]}"; do
    if [ -n "${MELISMA_APP_IDENTITY:-}" ]; then
        codesign --force --deep --options runtime --timestamp --sign "$MELISMA_APP_IDENTITY" "$bundle"
    else
        codesign --force --deep --sign - "$bundle"
    fi
    codesign --verify --strict --all-architectures "$bundle"
done

# ---- Component packages ----
# Bundles are marked as not relocatable: otherwise the Installer may update another
# copy it finds on the disk (e.g. in a build folder) instead of the install location.
make_component() { # <name> <install location>
    pkgbuild --analyze --root "$work/$1" "$work/$1.plist"
    plutil -replace 0.BundleIsRelocatable -bool NO "$work/$1.plist"
    pkgbuild --root "$work/$1" --component-plist "$work/$1.plist" --install-location "$2" \
        --identifier "io.github.jonontheradio.melisma.$1" --version "$version" "$work/pkgs/$1.pkg"
}
make_component vst3 "/Library/Audio/Plug-Ins/VST3"
make_component au "/Library/Audio/Plug-Ins/Components"
make_component app "/Applications"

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

# ---- Check what users will actually get ----
pkgutil --expand-full "$pkg" "$work/check"
ditto -x -k "$out_dir/Melisma-$version-macOS.zip" "$work/check-zip"
for bundle in "$work"/check/*/Payload/Melisma.* "$work/check-zip"/*/Melisma.*; do
    codesign --verify --strict --all-architectures "$bundle"
    echo "signature ok: ${bundle#"$work"/}"
done
if grep -A1 '<relocate>' "$work"/check/*/PackageInfo; then
    echo "a component is relocatable" >&2
    exit 1
fi

echo "Created:"
ls -lh "$out_dir"
