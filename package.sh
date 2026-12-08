#!/bin/sh
# Paket bauen: PRISM=<entpacktes prism-windows-x64> ./package.sh <version>
set -e
V=$1; R=$(cd "$(dirname "$0")" && pwd); P=$R/dist/pkg; PR="${PRISM:-$R/thirdparty/prism}"
rm -rf "$P" && mkdir -p "$P/USF4Access/licenses/prism"
cp "$R/build/dinput8.dll" "$P/"
cp "$R/build/USF4AccessSpeech.exe" "$R/build/USF4AccessSpeech64.exe" "$PR/dynamic/release/bin/prism.dll" "$P/USF4Access/"
cp -r "$PR/LICENSES" "$PR/NOTICE" "$P/USF4Access/licenses/prism/"
python3 - "$R" "$P" <<'PY'
import sys
R,P=sys.argv[1],sys.argv[2]
def w(src,dst,bom):
    s=open(src,encoding='utf-8-sig').read().replace('\r\n','\n').replace('\n','\r\n')
    open(dst,'w',encoding='utf-8-sig' if bom else 'utf-8',newline='').write(s)
for f in ['USF4Access_LIESMICH.txt','USF4Access_README.txt']: w(R+'/dist_src/'+f,P+'/'+f,True)
w(R+'/LICENSE',P+'/USF4Access/LICENSE.txt',False)
w(R+'/dist_src/THIRD_PARTY_NOTICES.txt',P+'/USF4Access/THIRD_PARTY_NOTICES.txt',False)
s=open(R+'/dist_src/USF4Access_Daten_sammeln.bat').read().replace('\r\n','\n').replace('\n','\r\n')
open(P+'/USF4Access_Daten_sammeln.bat','w',newline='').write(s)
PY
mkdir -p "$R/dist"
cd "$P" && rm -f "$R/dist/USF4Access_$V.zip" && zip -qr9 "$R/dist/USF4Access_$V.zip" dinput8.dll USF4Access_LIESMICH.txt USF4Access_README.txt USF4Access_Daten_sammeln.bat USF4Access
cd "$R" && rm -f "dist/USF4Access_${V}_Quellcode.zip" && zip -qr9 "dist/USF4Access_${V}_Quellcode.zip" src build.sh package.sh dist_src LICENSE -x "*/__pycache__/*"
echo "Paket: dist/USF4Access_$V.zip"
