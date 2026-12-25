# 계획 뷰 - 지오펜스

GeoFences를 사용하면 비행이 가능한 가상 영역 또는 비행이 _허용되지 않는_ 가상 영역을 만들 수 있습니다.
또한 허용된 지역을 벗어나 비행하는 경우 취해야 할 조치를 설정할 수 있습니다.

:::info
If GeoFence is not supported by the connected vehicle firmware, the **Fence** tab shows a message saying so instead of the GeoFence options.
:::

## Create a GeoFence

지오펜스를 생성하려면:

1. 계획 뷰로 이동

2. Select the **Fence** tab in the [Plan Editor Panel](plan_view.md#plan_editor_panel).
   The tab is enabled once the [planned home position](plan_view.md#planned_home) is set.

3. Insert a circular or polygon region by pressing the **+ Circle** or **+ Polygon** button at the top of the tab.
   A new region will be added to the map and to the list of fences below the buttons, and it becomes the selected fence.

:::tip
::: tip
버튼을 여러 번 눌러 여러 영역을 만들 수 있으므로 복잡한 지오펜스 정의를 생성할 수 있습니다.
:::

- 원형 영역:

  - 지도의 중앙 점을 드래그하여 지역을 이동
  - Resize the circle by dragging the dot on the edge of the circle (or you can change the **Radius** value in the fence inspector).

- :::

  - 채워진 점을 드래그하여 정점 이동
  - 채워진 정점 사이의 선에서 "채워지지 않은" 점을 클릭하여 새 정점을 만듭니다.

1. 기본적으로 새 지역은 _포함_ 영역으로 생성됩니다(차량은 지역 내에 있어야 함).
   Change them to exclusion zones (where the vehicle can't travel) by selecting _Exclude_ in the fence inspector.

2. Check a circular region's _Center on home_ checkbox in the fence inspector to keep it centred on the vehicle home position.
   The checkbox is offered when connected to a vehicle whose firmware supports these circles.

Depending on the firmware, the GeoFence section may also show fence parameters, for example the breach action. ArduPilot planes also offer a **Breach Return Point** that the vehicle flies to if it breaches the fence (with `FENCE_ACTION` set to Guided), at the altitude of the `FENCE_RET_ALT` parameter. Other ArduPilot vehicles and PX4 do not use a breach return point.

## 지오펜스 편집/삭제

Select a GeoFence region to edit by clicking it in the list on the **Fence** tab.
You can then edit the region on the map as described in the previous section, and change its settings in the inspector below the list.

Delete the selected region by pressing the delete button (trash icon) in the inspector.

## 지오펜스 업로드

The GeoFence is uploaded along with the rest of the plan using the **Upload** button in the [Plan Toolbar](plan_view.md#file).
