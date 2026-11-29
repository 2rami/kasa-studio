#!/bin/sh
set -eu
NATIVE_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
APP_NAME='Kasa Studio Native.app'
APP="$NATIVE_DIR/build/$APP_NAME"
OUT_DIR="$NATIVE_DIR/../release"

cmake --build "$NATIVE_DIR/build" --parallel 3
codesign --verify --deep --strict "$APP"

VERSION=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$APP/Contents/Info.plist")
ARCHS=$(lipo -archs "$APP/Contents/MacOS/Kasa Studio Native")
# 자산 이름이 arm64를 약속하므로 다른 구조로 지은 앱을 그 이름으로 내보내지 않는다.
[ "$ARCHS" = arm64 ] || { printf '%s\n' "arm64 빌드가 아니에요: $ARCHS" >&2; exit 1; }

DMG="$OUT_DIR/KasaStudio-$VERSION-macos-arm64.dmg"
mkdir -p "$OUT_DIR"
STAGE=$(mktemp -d "${TMPDIR:-/tmp}/kasa-studio-dmg.XXXXXX")
trap 'rm -rf "${STAGE:?}"' EXIT
ditto "$APP" "$STAGE/$APP_NAME"
# 개발 빌드에 함께 복사되는 예제 모델은 저장소와 같은 이유로 배포물에 넣지 않는다.
rm -rf "${STAGE:?}/$APP_NAME/Contents/Resources/models"
# 내려받은 SDK·글꼴 파일의 격리 속성이 복사돼 설치된 앱에 남는 것을 막는다.
xattr -cr "$STAGE/$APP_NAME"
codesign --force --sign - "$STAGE/$APP_NAME"
codesign --verify --deep --strict "$STAGE/$APP_NAME"
ln -s /Applications "$STAGE/Applications"
hdiutil create -volname "Kasa Studio $VERSION" -srcfolder "$STAGE" -fs HFS+ -format UDZO -ov "$DMG" >/dev/null
hdiutil verify "$DMG" >/dev/null
printf '%s\n' "$DMG"
shasum -a 256 "$DMG"
