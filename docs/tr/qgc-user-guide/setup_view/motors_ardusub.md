# Motorların Kurulumu (ArduSub)

ArduSub'un düzgün çalışması için motorların doğru şekilde kurulması gerekir.

ROV'nuzu yeni monte ettiyseniz, önce \*\* Manuel Test \*\* bölümünde iticilerin doğru çıkışlara bağlandığından emin olun.
Her kaydırıcıyı sürükleyin ve görüntülenen gövdeye göre _ doğru motorun _ döndüğünden emin olun.

Once you know that the thrusters are connected to the proper outputs you can check for _correct direction_ (forward/reverse) using either [automatic direction detection](#automatic) (recommended) or the [manual test](#manual).

## Manuel Test {#manual}

ArduSub motor kurulumu, motorları teker teker test etmenize olanak sağlar.
Kaydırıcılar, her motorun ileri veya geri modda döndürülmesine izin verir ve kaydırıcıların altındaki onay kutuları, tek tek iticilerin çalışmasını tersine çevrilmesine olanak tanır.

Sağdaki resim, her bir iticinin konumu ve yönü ile birlikte şu anda kullanımda olan gövdeyi gösterir.
Eğer gövde seçimi aracınıza uymuyorsa, önce [Frame ](../setup_view/airframe_ardupilot.md#ardusub) sekmesinden doğru gövdeyi seçin.

Motorları manuel olarak kurmak ve test etmek için sayfadaki talimatları okuyun ve uygulayın.

:::warning
Aracı devreye almak ve testi etkinleştirmek için anahtarı kaydırmadan önce motorların ve pervanelerin engellerden uzak olduğundan emin olun!
:::

## Otomatik Yön Algılama {#automatic}

ArduSub can detect the motor directions automatically.
Bu, her motora sinyal göndererek, gövdenin beklendiği gibi tepki verip vermediğini kontrol ederek ve gerekirse motoru ters çevirerek çalışır.
Bu işlem yaklaşık bir dakika sürer.

Otomatik motor yönü algılamasını gerçekleştirmek için \*\*Vehicle Setup->Motors \*\* sekmesine gidin, \*\* Auto-Detect Directions \*\* düğmesine tıklayın ve bekleyin.
İşlemle ilgili ek çıktı, işlem gerçekleşirken düğmenin yanında gösterilecektir.

:::warning
Bu prosedür hala motorların gövde görünümünde gösterildiği gibi _ doğru çıkışlara _ bağlanmasını gerektirir!
:::
