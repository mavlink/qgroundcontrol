# FFmpeg receiver (experimental)

A third network video receiver, `FFmpegVideoReceiver`, written directly on the FFmpeg libraries that the Qt kit
ships, to try in the application whether FFmpeg could replace GStreamer, and to measure it against the GStreamer and
Qt Multimedia receivers. It is a prototype, built for desktop Linux and Android only, and GStreamer stays the backend
the application uses until the FFmpeg one is chosen.

## Build and try it

`QGC_ENABLE_FFMPEG_VIDEO` is on by default, and builds the receiver where it can be built: on desktop Linux and on
Android, with a Qt kit that ships its own FFmpeg libraries and FFmpeg plugin implementation, as the kits of Qt's
installer do, with `make` and `sh` on a host that isn't Windows, and in no cross build but Android's. Any other build
leaves it out, and configure says so (`FFmpeg video backend not built: ...`). A build directory configured before the
option was on keeps it off:

```sh
cmake --preset default -DQGC_ENABLE_FFMPEG_VIDEO=ON
just build
```

The Qt kit has FFmpeg's libraries but not its headers. `CMakeLists.txt` here downloads the source of the FFmpeg
release the kit's libraries are (`QGC_FFMPEG_TAG`, `n9.0.2` for Qt 6.12.1, pinned by `QGC_FFMPEG_SOURCE_SHA256`)
into the CPM cache, and generates the headers into `build/ffmpeg-<tag>` with FFmpeg's `configure` and
`make install-headers`, which compile nothing: configure needs the network once, `sh`, `make` and a C compiler. For
Android, FFmpeg's `configure` is told the target and the NDK's compiler, so it runs nothing of what it compiles.
Configure fails when the headers' major versions differ from those of the kit's libraries: of their sonames, or on
Android, where the libraries' names carry no version, of the version libavcodec and libavformat hold as a string.

Those headers go ahead of every other include directory, and `FFmpegPointers.cc` fails to compile with the headers of
another FFmpeg release: GStreamer's Android SDK has those of its own FFmpeg, whose structs are laid out differently.

On Android, Qt's static library defines an exported `JNI_OnLoad()` in an object file that everything the receiver uses
of the library brings along, and QGroundControl has its own (`src/Android/AndroidInit.cc`). The build therefore links
a copy of the library in which Qt's `JNI_OnLoad()` is a local symbol (`objcopy --localize-symbol`), made in the build
directory. Nothing calls it then: the receiver gives FFmpeg the Java VM itself, and the native methods it would
register are those of Qt's plugin, which registers its own.

In the application, with a stream as the video source, choose **FFmpeg (experimental)** as the Video Backend on the
Video settings page; the streams restart with the new receiver. The page shows the decoder priority, the software
decoder threads and the RTP jitter latency for it as for GStreamer, in a build without GStreamer as well
(`VideoSettings::backendTakesDecoderSettings()`).

## Files

- `FFmpegVideoReceiver`: the `VideoReceiver`. GUI thread: the statistics, the recording's `RecordingPlan`, and the
  hand-off of each frame to the output's `QVideoSink`. Its base class `../Receiver/SessionVideoReceiver`, shared with
  the Qt Multimedia receiver, starts and ends the sessions: states and reconnects (`StreamSupervisor`) and the
  watchdog (`StreamWatchdog`).
- `FFmpegStreamSession`: one connection. A thread opens the stream with libavformat and reads it; a second one decodes
  it with libavcodec while an output displays it, and hands over each frame as it is decoded. A stop interrupts a
  blocking open or read through FFmpeg's interrupt callback.
- `FFmpegDecodeQueue`: the packets between the two, so that a slow decoder doesn't hold up the reading and the
  recording. A decoder more than a second behind skips to a keyframe, or goes on without one after two seconds.
- `FFmpegHardwareDecoderCheck`: notices a hardware decoder that opened and gives no pictures.
- `FFmpegStreamRecorder`: a recording, on a thread of its own: the packets the sessions hand it, copied into
  Matroska, MP4 or MOV.
- `FFmpegQtInternals`: the only file that uses Qt's FFmpeg plugin implementation (below).
- `FFmpegPointers`: owners of the FFmpeg objects.

## What it does

- Plays the five stream types of the other receivers: RTSP (`rtsp://`, `rtsps://`; `rtspt://` over TCP, through
  FFmpeg's `rtsp_transport`), H.264 (`udp://`) and H.265 (`udp265://`) RTP over UDP with payload type 96, and
  MPEG-TS over UDP (`mpegts://`) and TCP (`tcp://`).
- Puts the frames of RTP over UDP together itself (`RtpFrameAssembler`), each as its last packet arrives, once the
  stream's marker bits have proved right. FFmpeg's parser, which RTSP and MPEG-TS go through, gives a frame out as the
  next one starts: a frame's time later.
- Low delay: no input buffering (`fflags nobuffer`), no stream probing (`avformat_find_stream_info()` is not called:
  the decoder takes the picture's parameters from the stream), slice threads, and each frame shown as soon as it is
  decoded, with no clock; a frame the GUI thread hasn't shown when the next one arrives is dropped. RTP packets out
  of order are waited for the RTP jitter latency setting (for RTSP, FFmpeg's `max_delay`): in Low Latency Mode for 20 ms
  at most, and not at all for RTSP. That mode also sets the decoder's `low_delay` flag and tells MediaCodec that no
  frame is reordered, where an H.264 stream leaves it open (`H264FrameOrderHint`). More than one software decoder thread
  decodes on frame threads.
- Decodes on VA-API, then NVDEC, and on Android on MediaCodec, where the decoder and the device open, and in software
  otherwise. A hardware decoder that then gives no pictures for a second is opened again if it had worked, and
  replaced by software until the next connection if not. A forced software decoder or CPU video path
  (`DisplayConfig::gpuZeroCopy` off) decodes in software. Frames in GPU memory stay there: Qt's texture converter
  shows them, or maps them into memory where it has none for the platform.
- MediaCodec: FFmpeg's `h264_mediacodec` and `hevc_mediacodec` decoders, which render to a Surface that Qt's
  `QFFmpeg::getFormat()` gives them, and whose frames Qt shows as an external texture. They are opened with the
  picture's size and parameter sets, taken from the keyframe decoding starts at
  (`FFmpegStreamRecorder::completeParameters()`), and give each frame some milliseconds after its packet: the session
  waits for it for up to half the time between packets (`FFmpegStreamSession::_awaitFrame()`), and hands it over with
  the next packet otherwise. A stream MediaCodec refuses, such as 10-bit 4:4:4 H.264, is decoded in software.
- Shows the pictures after a lost one, damaged as they are, rather than wait for the next keyframe.
- Turns and mirrors the picture as the display orientation in an H.264 or H.265 stream says.
- Reconnects as the Qt Multimedia receiver does: a stream that fails, or sends nothing, or shows no picture, for the
  config's timeout. A UDP port nobody sends to yet is listened on for as long as it takes.
- Records the stream as it arrives, without re-encoding (`encodesRecordings()` is false), from the next keyframe, also
  with no output. MP4 and MOV are fragmented at each keyframe
  (`movflags +frag_keyframe+empty_moov+default_base_moof`), and every format is flushed as packets arrive, so a crash
  loses the video since the last keyframe only. A reconnect, and each hour, continue the recording in the next part.
- Statistics: frame rate, bitrate from the packets, frames dropped, codec, decoder, whether frames are in GPU memory,
  keyframe interval, RTP packets lost and jitter (UDP only), latency from a frame's arrival (for MPEG-TS, from the
  demuxer) to its handover to the display, uptime and reconnects, recording time and size.

## What it doesn't

- RTP statistics of an RTSP stream, whose lost packets and jitter FFmpeg counts only in its private RTP state:
  `packetsLost`, `lossPercent` and `jitterMs` stay -1. No RTP retransmission (RTCP NACK), no jitter buffer beyond the
  reordering wait.
- The decoder priority's hardware choices: only a forced software decoder is followed.
- `videoConversionElement`, GPU path fallback and decoder restart counters: GStreamer's only.
- Platforms other than Linux and Android; NVDEC is untried. Audio.
- Fast software decoding on Android: Qt builds its FFmpeg for Android without assembler code.

## Qt-internal

`FFmpegQtInternals.cc` links `Qt6::FFmpegMediaPluginImplPrivate`, the static library of Qt's FFmpeg media plugin,
whose API is internal to Qt and may change in any release, and `Qt6::MultimediaPrivate`. It uses
`QFFmpegVideoBuffer`, which turns a decoded `AVFrame`, a hardware one included, into a `QVideoFrame`;
`QFFmpeg::getFormat()`, the decoder's format choice that Qt's texture converters need; and
`QVideoFramePrivate::createFrame()`. On Android it also gives MediaCodec's frames a hardware frames context as Qt's
player does, with FFmpeg's own functions, and takes the system's CA certificates for `rtsps://` from Qt's
`QFFmpeg::androidFFmpegCaBundlePath()`. It compiles with Qt 6.12.1 only (`static_assert`). The application then
holds a second copy of the plugin's code beside the plugin itself; its symbols are not exported.

A new Qt version therefore needs the receiver looked at again before it builds: `QGC_FFMPEG_TAG` and its hash follow
the FFmpeg release of the kit (configure fails when they don't match its libraries), and the `static_assert` follows
once the Qt-internal calls are checked against the new Qt. Until then, set `QGC_ENABLE_FFMPEG_VIDEO` to `OFF`.

## Tests

`test/VideoManager/FFmpeg/FFmpegVideoReceiverStreamTest` plays the streams of `MockVideoStreamServer`, which GStreamer
sends: built with `QGC_ENABLE_FFMPEG_VIDEO` and GStreamer only. So is `VideoReceiverDelayTest`, beside it, which
measures the delay of one stream through the GStreamer, the Qt Multimedia and this receiver: briefly by default, in
full with `QGC_DELAY_RESULTS` naming a results file. Its class comment says what it reports. `test/VideoManager/Receiver/VideoReceiverContractTest`, built with GStreamer, runs each of its
cases against this receiver as well.
