#pragma once

#include <QtCore/qglobal.h>

#if defined(QGC_HAS_GST_DMABUF_GPU_PATH)

#include "GstHwVideoBuffer.h"
#include "GstHwVideoInfo.h"
#include "GstQtDmaBufImport.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>

class QRhi;

/// \brief Zero-copy QVideoFrame backing for GStreamer DMABuf samples. importTextures() (render thread) waits for the
/// producer's writes, then hands the planes to Qt's DMABuf importer under a GL QRhi, or imports them as VkImages under
/// a Vulkan QRhi (GstDmaBufVulkanImport). The buffer stays referenced until the textures are gone and the GPU has
/// drawn with them.
class GstDmaBufVideoBuffer final : public GstHwVideoBuffer
{
public:
    /// @p eglDisplay is Qt's EGLDisplay for an import under OpenGL (eglDisplayFor()); EGL_NO_DISPLAY otherwise.
    GstDmaBufVideoBuffer(GstSample* sample, const GstVideoInfo& videoInfo, const QVideoFrameFormat& format, EGLDisplay eglDisplay);

    /// @p context's importer when it is Qt's EGLDisplay, as under OpenGL. EGL_NO_DISPLAY when it is the Vulkan device,
    /// which EGL must never be asked about.
    static EGLDisplay eglDisplayFor(const HwVideoBufferContext& context);

    bool isDmaBuf() const override { return true; }

    HwVideoBufferPath path() const override { return HwVideoBufferPath::DmaBuf; }

    MapData map(QVideoFrame::MapMode mode) override;
    QVideoFrameTexturesUPtr importTextures(QRhi& rhi, QVideoFrameTexturesUPtr& oldTextures) override;
    bool validatePlaneHandles() const override;

    /// Failed imports of one layout in a row that disable the path for it: Qt's importer warns on every one.
    static constexpr int kMaxConsecutiveImportFailures = 30;

    /// How importTextures() ended, for the disable latch.
    using ImportOutcome = GstQtDmaBufImport::ImportOutcome;

    /// True once imports of @p layout failed in a way its later frames can't avoid; cleared by resetCachedState().
    static bool importDisabled(const GstHw::DmaBufLayout& layout) noexcept;
    static void resetCachedState() noexcept;

#ifdef QGC_UNITTEST_BUILD
    /// Feeds one unrecoverable import of a frame of @p layout into the disable latch.
    static void recordImportFailureForTest(const GstHw::DmaBufLayout& layout);
    /// Feeds the outcome of one import of this frame into the disable latch, as importTextures() does.
    void noteImportOutcomeForTest(ImportOutcome outcome) const;
    /// The wait on the producer's writes importTextures() runs before importing @p buffer; true once they completed.
    static bool waitForProducerWritesForTest(GstBuffer* buffer);
    /// Stands in for the fence of the GPU's work when a GL import's textures are deleted: @p fd turns readable once
    /// the test lets the GPU be done. -1 restores EGL's fence.
    static void setGpuFenceForTest(int fd);
#endif

private:
    /// The import itself; without textures, @p failure tells why when the driver refused or a dma-buf fd could not be
    /// duplicated.
    QVideoFrameTexturesUPtr importFrame(QRhi& rhi, ImportOutcome& failure);
#if defined(QGC_HAS_GST_DMABUF_VULKAN_IMPORT)
    QVideoFrameTexturesUPtr importVulkan(QRhi& rhi, GstBuffer* buffer, ImportOutcome& failure);
#endif
    QVideoFrameTexturesUPtr importGl(QRhi& rhi, GstBuffer* buffer, ImportOutcome& failure);
    /// Counts @p outcome in the run of failed imports of this frame's layout, which disables the path for it at
    /// kMaxConsecutiveImportFailures: a refusal by the driver, and a tiled frame that could not be imported. An fd
    /// that could not be duplicated counts for a tiled frame alone, which has no other way to the screen.
    void noteImportOutcome(ImportOutcome outcome) const;
    /// A vendor tiling from DMA_DRM caps: the memory has no CPU-readable layout.
    bool isTiled() const noexcept;

    bool hasCpuLayout() const override { return !isTiled() && GstHwVideoBuffer::hasCpuLayout(); }

    EGLDisplay _eglDisplay = EGL_NO_DISPLAY;
    const GstHw::DmaBufLayout _layout;
    /// eglfs quirk: DRM YUYV/UYVY fourcc imported as one image the driver converts to RGBA; 0 otherwise.
    quint32 _packedYuvFourcc = 0;
};

#endif  // QGC_HAS_GST_DMABUF_GPU_PATH
