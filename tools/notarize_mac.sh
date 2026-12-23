#!/bin/bash
# Send a signed app to Apple for notarization and attach the ticket.
# Needs NOTARY_KEY (path to the App Store Connect .p8 file), NOTARY_KEY_ID and NOTARY_ISSUER.
set -euo pipefail
app=$1
auth=(--key "$NOTARY_KEY" --key-id "$NOTARY_KEY_ID" --issuer "$NOTARY_ISSUER")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

ditto -c -k --keepParent --norsrc --noextattr "$app" "$work/app.zip"
echo "Waiting for Apple to notarize $(basename "$app")"
xcrun notarytool submit "$work/app.zip" "${auth[@]}" --wait --timeout 30m --output-format json > "$work/result.json" || true
status=$(plutil -extract status raw -o - "$work/result.json" 2>/dev/null || true)
if [[ $status != Accepted ]]; then
    cat "$work/result.json" >&2
    id=$(plutil -extract id raw -o - "$work/result.json" 2>/dev/null || true)
    [[ -z $id ]] || xcrun notarytool log "$id" "${auth[@]}" >&2 || true
    echo "Apple did not accept the app. Status: ${status:-unknown}" >&2
    exit 1
fi
xcrun stapler staple "$app"
xcrun stapler validate "$app"
spctl --assess --type execute --verbose "$app"
