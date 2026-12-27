# ArduCopter 튜닝

The _Tuning_ page (**Vehicle Config > Tuning**) is shown for Copter and helicopter vehicles.
It only shows settings the connected vehicle has, and changes are written to the vehicle immediately.
The per-axis rate gains, with live response charts, are on the _Tuning - Advanced_ page.

The Summary page shows the roll/pitch sensitivity, the AutoTune axes and the in-flight tuning parameter.

## Flight Response

Adjust the flight characteristics by moving the desired slider to the left or right:

- **Roll/pitch sensitivity** — slide right if the copter is sluggish, left if it is twitchy.
  The slider sets `ATC_RAT_RLL_P`, and the same value is copied to `ATC_RAT_RLL_I`, `ATC_RAT_PIT_P` and `ATC_RAT_PIT_I`.
- **Climb sensitivity** — slide right to climb more aggressively, left to climb more gently.
  The slider sets `PSC_ACCZ_P` (`PSC_D_ACC_P` from ArduPilot 4.7), and the I gain is set to twice its value.
- **RC roll/pitch feel** — `ATC_INPUT_TC`: slide left for crisp control, right for soft control.
- **Motor spin** — how fast the motors spin when armed (`MOT_SPIN_ARM`) and the minimum thrust in flight (`MOT_SPIN_MIN`).
  Spin while armed should be lower than minimum thrust.

## 자동 튜닝

자동 튜닝 기능은 큰 오버슈트 없이 최고의 응답을 제공하기 위한 속도 매개변수를 자동으로 조정합니다.

자동 튜닝 수행:

- Select which axes you would like to tune (`AUTOTUNE_AXES`).

  > **도움말** 모든 축을 한 번에 조정하려면 상당한 시간이 소요되어 배터리가 부족할 수 있습니다.
  > 이를 방지하려면 한 번에 하나의 축만 조종하는 것이 좋습니다.
  > :::

- Choose the transmitter channel (7 to 12) whose switch starts AutoTune.
  The page sets that channel's `RCn_OPTION` to AutoTune.
  이륙하기 전에 스위치가 낮은 위치에 있는 지 확인하십시오.

- 이륙하여 콥터를 AltHold에 넣습니다.

- 송신기 스위치로 자동튜닝 기능을 켭니다.

- 콥터는 몇 분 동안 지정된 축 주위를 경련합니다.

- 자동 튜닝이 완료되면 헬리콥터는 원래 설정으로 다시 변경됩니다.

- 자동튜닝 스위치를 다시 낮은 위치로 이동한 다음 다시 높음으로 이동하여 새 설정을 테스트합니다.

- 자동 튜닝 스위치를 낮은 위치로 이동하여 이전 설정을 테스트합니다.

- 새 설정을 저장하려면 자동 튜닝 스위치가 높은 위치에 있는 동안 착륙 및 해제하십시오.

참고:

- 자동 튜닝은 AltHold에서 수행되므로 콥터에는 AltHold에서 최소한으로 비행할 수 있는 튜닝이 되어있어야 합니다.
  자동 튜닝 스위치를 다시 낮은 위치로 이동하여 언제든지 자동 튜닝을 취소할 수 있습니다.
- 자동 튜닝 실행중 언제든지 송신기를 사용하여 멀티콥터의 위치를 변경할 수 있습니다.

### In-Flight Tuning

이것은 송신기 다이얼 채널 중 하나를 사용하여 비행 제어 매개변수를 조정할 수 있는 고급 옵션입니다.
Select the parameter to tune (`TUNE`) and specify the min/max for the values to assign to the dial (`TUNE_MIN`, `TUNE_MAX`).
The dial is the channel whose `RCn_OPTION` is _Transmitter Tuning_ (channel 6 on older firmware).
