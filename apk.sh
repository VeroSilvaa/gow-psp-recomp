#!/bin/bash
# Compila e monta o APK dos jogos ja convertidos em build/gen (gerar-apk.sh faz tudo, a partir das ISOs):
#   ./apk.sh <arm64-v8a|x86_64> [release|debug]     debug: grava registros e aceita argumentos de teste
set -e
cd "$(dirname "$0")"
ABI=${1:-arm64-v8a}; TYPE=${2:-release}; GAMES=
[ -f build/gen/UCUS98653_full/image.bin ] && GAMES=coo
[ -f build/gen/UCUS98737_full/image.bin ] && GAMES=${GAMES:+$GAMES,}gos
[ -n "$GAMES" ] || { echo "Nenhum jogo convertido: rode ./gerar-apk.sh com a sua ISO"; exit 1; }
JOBS=$(( ($(nproc) + 1) / 2 )); export JOBS
# um de cada vez: a primeira configuracao baixa as dependencias para build/deps, a mesma pasta para os dois
for g in ${GAMES//,/ }; do CONFIGURAR=1 ./android-cmake.sh $g $ABI > build/android_${g}_$ABI.log 2>&1 || { tail -30 build/android_${g}_$ABI.log; exit 1; }; done
declare -A PID
for g in ${GAMES//,/ }; do ./android-cmake.sh $g $ABI > build/android_${g}_$ABI.log 2>&1 & PID[$g]=$!; done
for g in ${GAMES//,/ }; do wait ${PID[$g]} || { grep -iE -A5 'error' build/android_${g}_$ABI.log | head -30; exit 1; }; done
cd android; ./gradlew --console=plain -q -Pabi=$ABI -Pjogos=$GAMES :app:assemble${TYPE^}
ls -la app/build/outputs/apk/$TYPE/app-$TYPE.apk
