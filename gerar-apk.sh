#!/bin/bash
# Gera, no seu PC, o APK com o jogo da sua propria ISO:
#   ./gerar-apk.sh "Chains of Olympus.iso" "Ghost of Sparta.iso"      (uma ou as duas; ISO ou CHD)
#   ABI=x86_64 ./gerar-apk.sh ...    para emulador        TIPO=debug ./gerar-apk.sh ...    com registros, para depurar
# O APK leva o codigo do jogo: e para o seu aparelho, nao publique nem repasse.
set -e
cd "$(dirname "$0")"; HERE=$PWD; cd - > /dev/null
ABI=${ABI:-arm64-v8a}; TIPO=${TIPO:-release}
[ $# -gt 0 ] || { sed -n '2,5s/^# \{0,1\}//p' "$HERE/gerar-apk.sh"; exit 2; }
DISCS=(); for d in "$@"; do [ -f "$d" ] || { echo "Nao achei: $d"; exit 1; }; DISCS+=("$(realpath "$d")"); done
cd "$HERE"
export ANDROID_HOME=${ANDROID_HOME:-$HOME/Android/Sdk}
for tool in cmake ninja python3 java c++; do command -v $tool > /dev/null || { echo "Falta instalar: $tool"; exit 1; }; done
[ -d "$ANDROID_HOME/ndk/27.2.12479018" ] || { echo "Falta o NDK 27.2.12479018 em $ANDROID_HOME (sdkmanager \"ndk;27.2.12479018\" \"platforms;android-35\")"; exit 1; }
mkdir -p build/eboot

echo "1/3 ferramenta de leitura do disco"
[ -f build/cmake_tools/build.ninja ] || cmake -S . -B build/cmake_tools -G Ninja -DCMAKE_BUILD_TYPE=Release -DGOW_TOOLS_ONLY=ON > build/cmake_tools.log 2>&1 || { tail -20 build/cmake_tools.log; exit 1; }
cmake --build build/cmake_tools --target gow_disc > build/build_tools.log 2>&1 || { tail -20 build/build_tools.log; exit 1; }

for disc in "${DISCS[@]}"; do
  ID=$(build/cmake_tools/gow_disc --disc "$disc" --id | head -1 | tr -d '\r-')
  case $ID in UCUS98653|UCUS98737) ;; *) echo "$disc: disco '$ID'. Servem UCUS98653 (Chains of Olympus) e UCUS98737 (Ghost of Sparta)"; exit 1;; esac
  echo "2/3 convertendo o codigo de $ID"
  build/cmake_tools/gow_disc --disc "$disc" --id --decrypt-eboot build/eboot/${ID}_EBOOT.BIN > /dev/null
  python3 -I recomp/recomp.py --elf build/eboot/${ID}_EBOOT.BIN --ghidra re/out/recomp/${ID}_EBOOT.BIN.recomp.json \
    --nids re/out/psp_nids_ppsspp.tsv --out build/gen/${ID}_full --difftest 0 --boot 0 --all > build/recomp_$ID.log 2>&1 || { tail -20 build/recomp_$ID.log; exit 1; }
done

echo "3/3 compilando (a primeira vez demora alguns minutos)"
./apk.sh $ABI $TIPO > build/apk.log 2>&1 || { tail -30 build/apk.log; exit 1; }
VERSION=$(sed -n "s/.*versionName '\(.*\)'.*/\1/p" android/app/build.gradle)
OUT=GoW-PSP-$VERSION-$ABI.apk
if [ $TIPO = debug ]; then OUT=${OUT%.apk}-com-registro.apk; fi
cp android/app/build/outputs/apk/$TIPO/app-$TIPO.apk "$OUT"
echo "Pronto: $HERE/$OUT"
