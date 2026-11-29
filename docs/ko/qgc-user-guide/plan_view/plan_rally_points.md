# 계획 뷰 - 랠리 포인트

랠리 포인트는 대체 착륙 또는 배회 장소입니다.
일반적으로 리턴/RTL 모드에서 홈 위치보다 더 안전하거나 더 편리한(예: 더 가까운) 목적지를 지정합니다.

:::info
If Rally Points are not supported by the connected vehicle firmware, the **Rally** tab shows a message saying so instead of the Rally Point options.
:::

## 랠리 포인트 사용법

랠리 포인트를 생성하려면:

1. 계획 뷰로 이동합니다.
2. Select the **Rally** tab in the [Plan Editor Panel](plan_view.md#plan_editor_panel).
   The tab is enabled once the [planned home position](plan_view.md#planned_home) is set.
3. 랠리 포인트를 지도에서 원하는 곳을 클릭합니다.
   - 각각에 대해 **R** 마커가 추가됩니다.
   - The currently active marker has a different color (green) and its editor is shown in the inspector below the list of rally points.
4. Make any rally point active by selecting it on the map or in the list on the **Rally** tab:
   - Move the active rally point by either dragging it on the map or editing the position fields in the inspector.
   - Set its altitude and altitude frame in the inspector.
   - Delete a rally point by pressing the delete button (trash icon) in the inspector.

## 랠리 포인트 업로드

Rally points are uploaded along with the rest of the plan using the **Upload** button in the [Plan Toolbar](plan_view.md#file).
