# God of War PSP no Android

O APK é gerado no seu PC, a partir da sua própria ISO, e depois lê essa ISO direto no aparelho, sem extrair nada. Este repositório não
traz nem distribui APK, ISO ou código dos jogos: o APK gerado leva o código do jogo, então é só para o seu aparelho.

## Gerar o APK (Linux, ou WSL no Windows)

1. Instale `cmake`, `ninja-build`, `python3`, `g++`, um JDK 17 e o SDK do Android (`platforms;android-35`, `build-tools`,
   `ndk;27.2.12479018`) em `~/Android/Sdk`, ou aponte `ANDROID_HOME` para ele.
2. Rode, com uma ou com as duas ISOs (UCUS98653 e UCUS98737):

       ./gerar-apk.sh "Chains of Olympus.iso" "Ghost of Sparta.iso"

3. Instale o `GoW-PSP-1.0.0-arm64-v8a.apk` que aparece na pasta, copie as mesmas ISOs para o aparelho, abra o app e escolha a pasta delas.

Precisa de um aparelho de 64 bits com Android 8 ou mais novo; Vulkan 1.1 para o desenho pela GPU. Para o emulador, `ABI=x86_64`.
O APK é assinado com a chave de depuração do seu PC (`~/.android/debug.keystore`): guarde-a, porque uma atualização só entra por cima, sem
perder os saves, com a mesma chave.

## Para quem mexe no código

`TIPO=debug ./gerar-apk.sh ...` gera a mesma versão com registros e com argumentos de teste pelo adb. Depois da primeira vez,
`./apk.sh arm64-v8a release` (ou `debug`) só recompila.

- `runtime/rt_android.c`: início, log, núcleos rápidos, medidor (texto da tela, `logs/<jogo>.log` e `logs/<jogo>_desempenho.csv`).
- `logs/gargalos.csv` (só no APK debug): uma linha para cada segundo em que o gargalo não foi "nenhum", com data, fase, quadro,
  configuração e todas as medidas. Fica de uma sessão para a outra; passando de 1 MB vira `gargalos_antigo.csv`. Para trazer:
  `adb pull /sdcard/Android/data/com.gowpsp.port/files/logs`
- `runtime/rt_live.h`: números e pedidos trocados entre o jogo e o app.
- `runtime/rt_geo.h`: triângulos em lotes e em outro núcleo. `RT_GEO=0` desliga, para comparar a imagem.
- `runtime/rt_host.c`, "pictures per second, automatic": o modo Ilimitado (30/45/60/90/120, até a tela do aparelho).
- `android/app/src/main/java/com/gowpsp/android`: telas, controles de toque e escolha da ISO (lida direto, sem extrair).

Teste pelo adb (APK debug), com a ISO já escolhida no app:

    adb shell "am start -n com.gowpsp.port/com.gowpsp.android.GameActivity --es game coo \
      --es args '--skip-movies|--god|--warp|mar_02_village|--res-scale|3|--fps|30'"

O gargalo só aparece quando quadros se perdem por excesso de trabalho: GPU, CPU-jogo, pipelines, som ou misto.

Tela cheia: a vista 3D fica mais larga; o menu do título não (a cena dele acaba nas bordas), e é esticado.

Medido no Galaxy A15 (Helio G99, Mali-G57), cerca de 40 s de jogo, `mar_02_village` e `att_020_bow`:

| | Chains of Olympus | Ghost of Sparta |
|---|---|---|
| 2x, alvo 60 | 58,2 fps | 58,3 fps |
| 3x, alvo 30 | 30,0 fps | 29,8 fps |
| 4x, alvo 30 | 29,6 fps | 29,5 fps |

"Procurar atualização" consulta as versões do repositório `UPDATE_REPO` (`android/app/build.gradle`): etiqueta `v1.0.1-android` maior que o
`versionName` instalado. O APK de cada aparelho é achado pelo nome (`arm64`, `x86_64`).

## Apoie o projeto

Se este port foi útil para você, considere apoiar com uma doação via **Pix** (qualquer valor):

<img src="../docs/images/pix-qrcode.png" alt="QR Code Pix para doação" width="220">
