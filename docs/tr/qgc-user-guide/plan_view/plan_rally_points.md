# Plan Ekranı - Toparlanma Noktaları

Toparlanma noktaları, iniş ya da oyalanma noktalarına alternatif noktalardır.
Genellikle Geri Dönüş / RTL modunda ana konumdan daha güvenli veya daha uygun (örneğin daha yakın) bir varış noktası sağlamak için kullanılırlar.

:::info
If Rally Points are not supported by the connected vehicle firmware, the **Rally** tab shows a message saying so instead of the Rally Point options.
:::

## Rally Point Usage

Toparlanma Noktası oluşturmak için:

1. Plan Ekranı'na gidin
2. Select the **Rally** tab in the [Plan Editor Panel](plan_view.md#plan_editor_panel).
   The tab is enabled once the [planned home position](plan_view.md#planned_home) is set.
3. Haritanın neresinde toparlanma noktası olmasını istiyorsanız tıklayın.
   - Her biri için bir **R** işareti eklenir
   - The currently active marker has a different color (green) and its editor is shown in the inspector below the list of rally points.
4. Make any rally point active by selecting it on the map or in the list on the **Rally** tab:
   - Move the active rally point by either dragging it on the map or editing the position fields in the inspector.
   - Set its altitude and altitude frame in the inspector.
   - Delete a rally point by pressing the delete button (trash icon) in the inspector.

## Upload Rally Points

Rally points are uploaded along with the rest of the plan using the **Upload** button in the [Plan Toolbar](plan_view.md#file).
