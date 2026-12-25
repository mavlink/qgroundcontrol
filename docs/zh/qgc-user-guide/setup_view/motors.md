# 电机设置

电机设置用于测试单个电机/舵机（例如，验证电机是否按正确方向旋转）。

:::tip
这些指示适用于PX4和ArduPilot上的大多数载具类型。针对特定飞行器的说明作为子主题提供（例如[电机设置（ArduSub）](../setup_view/motors_ardusub.md)）。
:::

## 测试步骤

要测试的电机：

1. 卸下所有螺旋桨。

   ::: warning
   在启动电机前，必须取下螺旋桨！
   :::

2. (_PX4-only_) 启用安全开关 - 如果使用该开关的话。

3. 滑动开关以启用电机滑块和按钮（标签为：_已移除螺旋桨 - 启用滑块和电机_）。

4. 调节滑块以选择电机功率。

5. 按下对应的电源按钮，然后确认它朝正确方向旋转。

   ::: info
   3秒后发动机将自动停止旋转。您也可以按“停止”按钮来阻止发动机。如果没有电机转动，调高 “油门百分比” 后再试。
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

## 附加信息

- [Basic Configuration > Motor Setup](https://docs.px4.io/main/en/config/actuators.html) (_PX4 User Guide_) - This contains additional PX4-specific information.
- [电调与电机](https://ardupilot.org/copter/docs/connect-escs-and-motors.html#motor-order-diagrams) - 这是所有机架的电机顺序图
