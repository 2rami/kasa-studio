import json, sys
from pathlib import Path
path = Path(sys.argv[1])
data = json.loads(path.read_text(encoding='utf-8'))
assert data['modelReady']
assert data['glError'] == data['avatarGlError'] == data['uiGlError'] == 0
assert not data['mainVisible'] and not data['petVisible']
assert data['petTransparent'] and data['petFloating'] and data['clickThroughChecked']
assert data['petAlpha']['transparentPixels'] > 100 and data['petAlpha']['visiblePixels'] > 100
assert data['petAlpha']['coloredPixels'] > 100
assert data['avatar']['texture']['coloredPixels'] > 100
assert not data['services']['error']
print('C++ 서비스·공식 SDK 렌더·투명 펫 검증 통과')
print(path.parent)
