# 모터 설정

모터 설정은 개별 모터와 서보를 테스트합니다(예: 모터가 올바른 방향으로 회전 여부 확인).

:::tip
이 지침은 PX4 및 ArduPilot의 대부분의 기체 유형에 적용됩니다.
기체별 설명서는 하위 주제로 제공됩니다(예: [모터 설정(ArduSub)](../setup_view/motors_ardusub.md)).
:::

## 테스트 절차

모터를 테스트하려면:

1. 프로펠러를 분리하십시오.

   > **경고** 모터를 작동하기 전에 프로펠러를 제거하여야 합니다!
   > :::

2. (_PX4 전용_) 안전 스위치 활성화(장착된 경우)

3. Slide the switch to enable motor slider and buttons (labeled: _Propellers are removed - Enable slider and motors_).

4. Adjust the slider to select the power for the motors.

5. Press the button corresponding to the motor and confirm it spin in the correct direction.

   ::: info
   The motors will automatically stop spinning after 3 seconds.
   You can also stop the motor by pressing the 'Stop' button.
   If no motors turn, raise the “Throttle %” and try again.
   :::

## Motor Identification (ArduCopter)

Motor identification checks that each motor is connected to the flight controller output that ArduPilot expects for its position on the frame, and can fix the motor order if it is wrong.

It is offered for ArduCopter frames where every motor has its own position.
It is not shown for coaxial frames such as Y6 and OctaQuad, for quad V-tail and A-tail frames, or when the frame class and type are not set.

To identify the motors:

1. Remove all propellers and enable the motors and slider as described in [Test Steps](#test-steps).

2. Set the throttle high enough to spin a motor.

3. Press **Identify Motors**.
   The first motor (A) pulses for one second, and keeps pulsing until you answer.

4. On the frame diagram, click the position where the pulsing motor is.
   The top of the diagram is the front of the vehicle.
   The next motor then starts pulsing.

5. Repeat until every motor has a position.

Press **Cancel**, **Stop** or turn the motor switch off to stop at any time.
Identification also stops by itself if the vehicle rejects the motor test or the connection is lost.

When all motors are identified, each position shows the letter of the motor that spun there:

- A green position has the expected motor.
- A red position has the wrong motor, and shows the motor that was expected there.

If any position is red, the page lists the `SERVOn_FUNCTION` settings that would fix the motor order.
Press **Apply Motor Order Fix** to change them, then reboot the vehicle and run the identification again to confirm.
**Identify Motors** is disabled while a motor test is running or the vehicle needs a reboot.

:::info
The fix only reassigns outputs that are already set to a motor function.
If no changes are listed, check the frame class and type settings and which output each motor is connected to.
:::

## 추가 정보

- [Basic Configuration > Motor Setup](https://docs.px4.io/main/en/config/actuators.html) (_PX4 User Guide_) - This contains additional PX4-specific information.
- [ESCS and Motors](https://ardupilot.org/copter/docs/connect-escs-and-motors.html#motor-order-diagrams) - This is the Motor order diagrams for all frames
