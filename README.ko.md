# KpqC 임베디드 벤치마크

[English](README.md) · **한국어**

ESP32-S3에서 **HAETAE-3 전자서명**과 **SMAUG-T3 공개키 암호 및 키 캡슐화**를 실행하고 연산별 소요 시간, CPU 사이클, 펌웨어 메모리 사용량을 측정합니다. 두 Arduino 스케치는 기본 1,000회 반복하며, 매회 연산 결과를 확인합니다.

| 스케치 | 측정 연산 | 동작 확인 | 루프 태스크 스택 |
| --- | --- | --- | ---: |
| [HAETAE-3](HAETAE-3/HAETAE-3.ino) | 키 생성, 서명, 검증 | 매회 새로 생성한 32바이트 메시지의 서명 검증 | 32 KiB |
| [SMAUG-T3](SMAUG-T3/SMAUG-T3.ino) 공개키 암호 | 키 생성, 암호화, 복호화 | 원문과 복호화 결과의 일치 여부 | 24 KiB |
| [SMAUG-T3](SMAUG-T3/SMAUG-T3.ino) 키 캡슐화 | 키 생성, 캡슐화, 역캡슐화 | 양쪽에서 얻은 공유 비밀값의 일치 여부 | 동일 태스크 |

SMAUG-T3 스케치는 측정 전에 데이터 패킹과 언패킹을 한 번 확인합니다. 이후 매 반복에서 공개키 암호(PKE)와 키 캡슐화(KEM)를 모두 측정합니다.

## ESP32-S3에서 실행하기

각 스케치의 `src/`에 필요한 C 소스가 들어 있습니다. 스케치 폴더 구조를 그대로 유지하면 별도 암호 라이브러리를 설치할 필요가 없습니다.

1. Arduino IDE의 보드 매니저에서 **esp32 by Espressif Systems 3.3.5**를 설치합니다. 패키지가 보이지 않으면 환경 설정에서 [Espressif 보드 매니저 URL](https://espressif.github.io/arduino-esp32/package_esp32_index.json)을 추가합니다.
2. **ESP32S3 Dev Module**과 보드가 연결된 포트를 선택합니다. 플래시 용량과 USB 설정은 사용하는 보드에 맞춥니다.
3. `HAETAE-3/HAETAE-3.ino` 또는 `SMAUG-T3/SMAUG-T3.ino`를 열고 한 번에 하나씩 업로드합니다.
4. 시리얼 모니터를 **115200 baud**로 열고 보드를 리셋합니다. 리셋할 때마다 벤치마크를 한 번 실행합니다.

### Arduino CLI로 빌드하기

저장소 최상위 폴더에서 실행합니다. 앞의 두 명령은 보드 패키지를 처음 설정할 때만 필요합니다.

```sh
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.3.5 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli compile --fqbn esp32:esp32:esp32s3 HAETAE-3
arduino-cli compile --fqbn esp32:esp32:esp32s3 SMAUG-T3
```

## 빌드 시 메모리 사용량

Arduino CLI 1.3.1과 Arduino-ESP32 3.3.5에서 `esp32:esp32:esp32s3` 기본 설정으로 두 스케치를 컴파일했습니다.

| 스케치 | 프로그램 저장 공간 | 전역·정적 RAM | 링크 시점의 남은 RAM |
| --- | ---: | ---: | ---: |
| HAETAE-3 | 313,715 B | 267,024 B (81%) | 60,656 B |
| SMAUG-T3 | 300,419 B | 75,776 B (23%) | 251,904 B |

**HAETAE-3 빌드에서 메모리 부족 경고가 발생했습니다.** 남은 공간에는 실행 중 할당하는 메모리와 태스크 스택도 들어가야 합니다. 보드에서 실행할 때 재부팅 여부와 남은 힙 및 스택의 최솟값을 확인하세요. 표의 수치는 빌드 도구가 보고한 값이며, 이번 공개본은 실물 보드에서 별도로 실행하지 않았습니다.

## 측정 결과 읽기

시작할 때 `HAETAE mode = 3` 또는 `CRYPTO_ALGNAME: smaugt_mode3`가 표시되는지 확인합니다. 기본 설정에서 정상 종료하면 마지막에 `PASS: 1000 iterations completed.`가 출력됩니다. 기능 검증이 실패하면 통계를 출력하기 전에 중지합니다. 실행이 중단되거나 워치독 오류가 발생한 경우에는 결과를 비교에서 제외합니다.

| 출력 항목 | 해석 |
| --- | --- |
| Average | 연산별 산술평균입니다. 각 함수 호출 전후에 `millis()`와 `ESP.getCycleCount()`를 읽어 차이를 기록합니다. |
| Upper median | 시간과 사이클을 각각 정렬한 뒤, 표본이 1,000개일 때 501번째 값을 출력합니다. |
| BSS와 Data | 측정용 배열을 포함한 펌웨어 전체의 정적 메모리 영역 크기입니다. |
| Current / minimum free heap | 종료 시점에 남은 힙과 부팅 이후 남은 힙의 최솟값입니다. |
| Stack high-water mark | 실행 중 해당 태스크에 남아 있던 스택 공간의 최솟값입니다. |

밀리초 단위로는 짧은 연산의 차이를 구분하기 어렵습니다. 결과를 비교할 때는 CPU 사이클과 함께 보드, CPU 주파수, 코어 버전, 빌드 설정, 반복 횟수를 기록합니다. 메모리 수치에는 Arduino 런타임과 벤치마크 코드도 포함됩니다. 1,000회 기준으로 측정 배열만 HAETAE에서 24,000바이트, SMAUG-T에서 48,000바이트를 사용합니다.

## 구현과 설정

- **ESP32 이식** — 테스트 입력 생성에 `esp_random()`을 사용합니다. 루프 태스크의 스택 크기를 지정하고 반복 중 태스크 워치독을 갱신합니다. HAETAE는 큰 작업 버퍼를 정적으로 할당하고 서명 과정에서 주기적으로 다른 태스크에 실행 기회를 넘깁니다. 각 벤치마크는 단일 태스크에서 실행합니다.
- **파라미터와 반복 횟수** — [HAETAE 설정](HAETAE-3/src/config.h)과 [SMAUG-T 설정](SMAUG-T3/src/config.h)에서 파라미터를 지정합니다. 반복 횟수는 각각 스케치의 `Iterations`와 `ITERATION`을 양의 정수로 바꾸고 다시 빌드합니다. 반복 횟수에 비례해 측정용 배열이 커집니다.
- **검증 범위** — 이 코드는 연구용 기능 확인 및 보드 성능 측정에 사용합니다. 실행 시간과 메모리 수치는 실제 보드에서 측정해야 합니다. 두 모드의 실측 로그는 포함하지 않았습니다.

## 원 구현과 기여 범위

원 암호 알고리즘 구현은 Team HAETAE와 Team SMAUG-T에서 제공했습니다. 이 저장소는 해당 C 구현을 바탕으로 ESP32에 맞춘 코드, Arduino 테스트 스케치, 시간 및 메모리 측정 기능을 제공합니다. 원본 버전과 라이선스는 [외부 소프트웨어 고지](THIRD_PARTY_NOTICES.md)에 정리했습니다.
