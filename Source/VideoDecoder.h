#pragma once
#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <atomic>

extern "C"
{
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/avutil.h>
}

// Decodes frames from a video file on a background thread.
// Call setTarget(seconds) and read back the frame with getFrame().
class VideoDecoder : private juce::Thread
{
public:
    VideoDecoder() : juce::Thread("Video decoder") { startThread(); }
    ~VideoDecoder() override
    {
        stopThread(4000);
        closeInternal();
    }

    bool open(const juce::File& file)
    {
        const juce::ScopedLock sl(decLock);
        closeInternal();

        if (avformat_open_input(&fmt, file.getFullPathName().toRawUTF8(), nullptr, nullptr) < 0)
        { fmt = nullptr; return false; }
        if (avformat_find_stream_info(fmt, nullptr) < 0) { closeInternal(); return false; }

        const AVCodec* codec = nullptr;
        streamIndex = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
        if (streamIndex < 0 || codec == nullptr) { closeInternal(); return false; }

        AVStream* st = fmt->streams[streamIndex];
        codecCtx = avcodec_alloc_context3(codec);
        if (codecCtx == nullptr || avcodec_parameters_to_context(codecCtx, st->codecpar) < 0)
        { closeInternal(); return false; }
        codecCtx->thread_count = 4;
        codecCtx->thread_type = FF_THREAD_SLICE;
        if (avcodec_open2(codecCtx, codec, nullptr) < 0) { closeInternal(); return false; }

        frame = av_frame_alloc();
        pkt = av_packet_alloc();
        timeBase = av_q2d(st->time_base);
        startTs = st->start_time != AV_NOPTS_VALUE ? st->start_time : 0;

        const AVRational fr = av_guess_frame_rate(fmt, st, nullptr);
        const double fps = (fr.num > 0 && fr.den > 0) ? av_q2d(fr) : 30.0;
        frameDur = 1.0 / juce::jlimit(1.0, 240.0, fps);

        double dur = 0.0;
        if (fmt->duration > 0) dur = (double) fmt->duration / AV_TIME_BASE;
        else if (st->duration > 0) dur = (double) st->duration * timeBase;
        duration = dur;
        srcWidth = codecCtx->width;
        srcHeight = codecCtx->height;
        fpsValue = 1.0 / frameDur;

        const int srcW = codecCtx->width, srcH = codecCtx->height;
        dstW = juce::jmin(srcW, 960);
        dstH = juce::jmax(2, ((int) ((double) srcH * dstW / juce::jmax(1, srcW))) & ~1);

        curPts = -1.0e9; curDur = frameDur; eof = false; draining = false;
        {
            const juce::ScopedLock fl(frameLock);
            latest = juce::Image();
        }
        opened = true;
        return true;
    }

    void close()
    {
        const juce::ScopedLock sl(decLock);
        closeInternal();
    }

    bool isOpen() const { return opened.load(); }
    double getDuration() const { return duration.load(); }
    int getWidth() const { return srcWidth.load(); }
    int getHeight() const { return srcHeight.load(); }
    double getFps() const { return fpsValue.load(); }
    void setTarget(double seconds) { target = seconds; notify(); }

    juce::Image getFrame() const
    {
        const juce::ScopedLock sl(frameLock);
        return latest;
    }

private:
    void closeInternal()
    {
        opened = false;
        duration = 0.0;
        if (swsCtx != nullptr) { sws_freeContext(swsCtx); swsCtx = nullptr; }
        if (frame != nullptr) av_frame_free(&frame);
        if (pkt != nullptr) av_packet_free(&pkt);
        if (codecCtx != nullptr) avcodec_free_context(&codecCtx);
        if (fmt != nullptr) avformat_close_input(&fmt);
        streamIndex = -1;
    }

    void run() override
    {
        while (!threadShouldExit())
        {
            {
                const juce::ScopedLock sl(decLock);
                if (fmt != nullptr)
                {
                    const double t = target.load();
                    if (t >= 0.0 && t <= duration.load() + 0.5)
                        step(t);
                }
            }
            wait(5);
        }
    }

    void step(double t)
    {
        const bool covers = curPts > -1.0e8 && t >= curPts - 0.004 && t < curPts + curDur;
        if (covers) return;
        if (eof && t >= curPts) return; // past the last frame: keep showing it

        if (curPts < -1.0e8 || t < curPts || t > curPts + 1.5)
            seekTo(t);

        while (!threadShouldExit())
        {
            if (!decodeNext()) { eof = true; break; }
            if (curPts + curDur > t) break;
        }
        if (curPts > -1.0e8) publish();
    }

    void seekTo(double t)
    {
        AVStream* st = fmt->streams[streamIndex];
        const int64_t ts = (int64_t) (t / timeBase) + startTs;
        av_seek_frame(fmt, streamIndex, ts, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(codecCtx);
        draining = false;
        eof = false;
        curPts = -1.0e9;
        (void) st;
    }

    bool decodeNext()
    {
        for (;;)
        {
            const int r = avcodec_receive_frame(codecCtx, frame);
            if (r == 0)
            {
                int64_t p = frame->best_effort_timestamp;
                if (p == AV_NOPTS_VALUE) p = frame->pts;
                if (p == AV_NOPTS_VALUE) { curPts += curDur; }
                else curPts = (double) (p - startTs) * timeBase;
                curDur = frameDur;
                return true;
            }
            if (r != AVERROR(EAGAIN)) return false; // end of file or error

            for (;;)
            {
                const int rr = av_read_frame(fmt, pkt);
                if (rr < 0)
                {
                    if (draining) return false;
                    avcodec_send_packet(codecCtx, nullptr);
                    draining = true;
                    break;
                }
                if (pkt->stream_index == streamIndex)
                {
                    avcodec_send_packet(codecCtx, pkt);
                    av_packet_unref(pkt);
                    break;
                }
                av_packet_unref(pkt);
            }
        }
    }

    void publish()
    {
        if (frame == nullptr || frame->width <= 0 || frame->data[0] == nullptr) return;

        juce::Image img(juce::Image::RGB, dstW, dstH, false);
        {
            juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
            swsCtx = sws_getCachedContext(swsCtx, frame->width, frame->height, (AVPixelFormat) frame->format,
                                          dstW, dstH, AV_PIX_FMT_BGR24, SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (swsCtx == nullptr) return;
            uint8_t* dst[4] = { bd.data, nullptr, nullptr, nullptr };
            int dstStride[4] = { bd.lineStride, 0, 0, 0 };
            sws_scale(swsCtx, frame->data, frame->linesize, 0, frame->height, dst, dstStride);
        }
        const juce::ScopedLock sl(frameLock);
        latest = img;
    }

    juce::CriticalSection decLock;
    mutable juce::CriticalSection frameLock;
    juce::Image latest;

    AVFormatContext* fmt = nullptr;
    AVCodecContext* codecCtx = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* pkt = nullptr;
    SwsContext* swsCtx = nullptr;
    int streamIndex = -1;
    int64_t startTs = 0;
    double timeBase = 0.0, frameDur = 1.0 / 30.0, curPts = -1.0e9, curDur = 1.0 / 30.0;
    int dstW = 2, dstH = 2;
    bool eof = false, draining = false;

    std::atomic<bool> opened { false };
    std::atomic<double> duration { 0.0 };
    std::atomic<int> srcWidth { 0 }, srcHeight { 0 };
    std::atomic<double> fpsValue { 30.0 };
    std::atomic<double> target { -1.0 };
};
