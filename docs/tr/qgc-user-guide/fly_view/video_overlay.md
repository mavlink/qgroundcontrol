# Video Overlay

When QGroundControl is recording a video stream to a file, it will also export a subtitle file with telemetry data that can be used to overlay the telemetry on the video during playback. Whichever telemetry values are selected for display in the telemetry [values widget](instrument_panel.md) will also be exported to the overlay. The overlay values are updated at 1Hz, and each update carries the date and time it was taken, shown at the top left of the video.
To record without it, turn off **Save Telemetry Subtitles** in [Application Settings > Video](../settings_view/video.md#local-video-storage).

Seçilen değerler ekran kullanımını optimize etmek için 3 sütun halinde düzenlenmiştir.

## Live Overlay

**Telemetry Overlay** (under **Video Display** in the [video stream instrument page](camera_tools.md#video_instrument_page),
in the video indicator's expanded page and in [Application Settings > Video](../settings_view/video.md#video-display))
shows the same values along the bottom of the video while you fly,
updated twice a second, and follows changes to the telemetry bar. It keeps showing the current values while the video
is frozen or lost. It is off by default, and appears over the main video stream or a USB camera. It isn't part of
recordings, whose telemetry goes to the subtitle file.

## Oynatma

The [Video Recordings](../analyze_view/video_recordings.md) page in _Analyze Tools_ plays a recording with its
overlay. It can also be used with any player that [supports the SubStation Alpha](https://en.wikipedia.org/wiki/SubStation_Alpha#Players_and_renderers) subtitle format.
Çoğu oynatıcı videoyu oynatmayı denediğinizde iki dosyayı birden açacaktır. QGC tarafından oluşturuldukları gibi, iki dosyanında aynı dosyada aynı isimle olması gerekmektedir.

## Handbrake'i Kullanarak Kalıcı Video Altyazıları

Altyazılar [HandBrake](https://handbrake.fr/)'i kullanarak kalıcı olarak video dosyalarına eklenebilir.
Bu, altyazıları tüm oynatıcılar için kalıcı olarak görünür yapacaktır.

**HandBrake**'i açın, ana arayüzünü göreceksiniz.
**Open**'a tıklayın ve video dosyasını seçin.

Video dosyası yüklenirken, subtitles sekmesine geçin.
Altyazı dosyasını yüklemek için **Add**'e tıklayın.

**import SSA**'ı seçin ( [ASS](https://en.wikipedia.org/wiki/SubStation_Alpha#Advanced_SubStation_Alpha) SSA'nın bir uzantısıdır).

Videonuza karşılık gelen **.ass** dosyasını videonuza yükleyin ve **Burn into video**'u işaretleyin.

Yeni dosyanın nereye kaydedilmesini istediğinizi seçin ve **Start**'a tıklayın.

Bu, altyazıyı ve videoyu yeni bir dosyaya yazmaya başlayacaktır.
