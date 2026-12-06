# Plan Ekranı - Coğrafi Sınır

Coğrafi Sınırlar, aracınızın içinde uçmasına izin verilen ya da _izin verilmeyen_ sanal bölgeler oluşturmanıza olanak sağlar.
Ayrıca eğer izin verilen alanın dışına çıkıldığında yaplıacak eylemi de ayarlayabilirsiniz.

:::info
If GeoFence is not supported by the connected vehicle firmware, the **Fence** tab shows a message saying so instead of the GeoFence options.
:::

## Create a GeoFence

Coğrafi Sınır Oluşturmak için:

1. Plan Ekranı'na gidin

2. Select the **Fence** tab in the [Plan Editor Panel](plan_view.md#plan_editor_panel).
   The tab is enabled once the [planned home position](plan_view.md#planned_home) is set.

3. Insert a circular or polygon region by pressing the **+ Circle** or **+ Polygon** button at the top of the tab.
   A new region will be added to the map and to the list of fences below the buttons, and it becomes the selected fence.

:::tip
::: tip
Butonlara birden çok kez basarak birden çok bölge oluşturabilirsiniz, böylece karmaşık coğrafi sınırlar oluşturulabilir.
:::

- Dairesel Bölge:

  - Merkezi noktayı kaydırarak bölgeyi haritada hareket ettirin
  - Resize the circle by dragging the dot on the edge of the circle (or you can change the **Radius** value in the fence inspector).

- Coğrafi Sınır Oluşturma

  - İçi dolu noktaları sürükleyerek köşeleri hareket ettirin
  - İçi dolu noktaların arasındaki içi boş noktalara basarak yeni köşeler oluşturun.

1. Varsayılan olarak, _inclusion_ bölgeleri olarak yeni bölgeler oluşturulur (araçlar bölge içinde kalmalıdır).
   Change them to exclusion zones (where the vehicle can't travel) by selecting _Exclude_ in the fence inspector.

2. Check a circular region's _Center on home_ checkbox in the fence inspector to keep it centred on the vehicle home position.
   The checkbox is offered when connected to a vehicle whose firmware supports these circles.

Depending on the firmware, the GeoFence section may also show fence parameters, for example the breach action. ArduPilot planes also offer a **Breach Return Point** that the vehicle flies to if it breaches the fence (with `FENCE_ACTION` set to Guided), at the altitude of the `FENCE_RET_ALT` parameter. Other ArduPilot vehicles and PX4 do not use a breach return point.

## GeoFence Düzenleme/Silme

Select a GeoFence region to edit by clicking it in the list on the **Fence** tab.
You can then edit the region on the map as described in the previous section, and change its settings in the inspector below the list.

Delete the selected region by pressing the delete button (trash icon) in the inspector.

## Upload a GeoFence

The GeoFence is uploaded along with the rest of the plan using the **Upload** button in the [Plan Toolbar](plan_view.md#file).
