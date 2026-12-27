//
// Created by cpasjuste on 12/12/16.
//

#include "cross2d/c2d.h"

using namespace c2d;

static int16_t *dc_buf = nullptr;
static snd_stream_hnd_t stream_hnd = SND_STREAM_INVALID;
// stream start/stop (main thread) and poll (audio thread) must not race:
// kos asserts when polling a stream which is not started ("stream->channels != 0")
static mutex_t stream_mutex = MUTEX_INITIALIZER;
static bool stream_started = false;

#if __GNUC__ < 6
// OLD KOS (https://github.com/Cpasjuste/kos/tree/gcc-5.2.0)
static DCAudio *dcAudio;
#endif

static void *audioCb(snd_stream_hnd_t hnd, int smp_req, int *smp_recv) {

#if __GNUC__ < 6
// OLD KOS (https://github.com/Cpasjuste/kos/tree/gcc-5.2.0)
    auto *audio = dcAudio;
#else
    auto *audio = (DCAudio *) snd_stream_get_userdata(hnd);
#endif
    audio->lock();
    audio->getSampleBuffer()->pull(dc_buf, smp_req >> 1);
    audio->unlock();
    *smp_recv = smp_req;

    return dc_buf;
}

// time to wait between two checks of the audio buffers (ms).
// the thread must sleep, or it uses all the cpu time it can get (half of it when another thread is busy)
#define AUDIO_POLL_DELAY 3

static int audioThread(void *data) {

    auto audio = (DCAudio *) data;

    snd_stream_init();
    stream_hnd = snd_stream_alloc(audioCb, audio->getSamplesSize());
#if __GNUC__ < 6
// OLD KOS (https://github.com/Cpasjuste/kos/tree/gcc-5.2.0)
    dcAudio = audio;
#else
    snd_stream_set_userdata(stream_hnd, audio);
#endif

    // audio may have been resumed before the stream was allocated
    mutex_lock(&stream_mutex);
    if (!audio->isPaused() && !stream_started) {
        snd_stream_start(stream_hnd, audio->getSampleRate(), audio->getChannels() - 1);
        stream_started = true;
    }
    mutex_unlock(&stream_mutex);

    // this thread is sleeping most of the time: be sure it's not late when others are busy
    thd_set_prio(thd_get_current(), PRIO_DEFAULT - 1);

    while (audio->isAvailable()) {
        while (audio->isAvailable() &&
               (audio->isPaused() || audio->getSampleBufferQueued() < audio->getSamplesSize() >> 1)) {
            //printf("audioCb: req: %i, filled: %i\n", smp_req, filled);
            thd_sleep(AUDIO_POLL_DELAY);
        }
        mutex_lock(&stream_mutex);
        if (stream_started) {
            snd_stream_poll(stream_hnd);
        }
        mutex_unlock(&stream_mutex);
        thd_sleep(AUDIO_POLL_DELAY);
    }

    return 0;
}

DCAudio::DCAudio(int freq, int samples, C2DAudioCallback cb) : Audio(freq, samples, cb) {

    if (!available) {
        return;
    }

    thread = new C2DThread(audioThread, this);
    dc_buf = (int16_t *) malloc(getSamplesSize());
    memset(dc_buf, 0, getSamplesSize());
    paused = true;

    printf("DCAudio: available = %i, samples = %i, buffer size = %i, tid: %i\n",
           available, m_samples, getSamplesSize(), thd_get_current()->tid);
}

void DCAudio::pause(int pause) {
    Audio::pause(pause);
    mutex_lock(&stream_mutex);
    if (pause) {
        if (stream_started) {
            snd_stream_stop(stream_hnd);
            stream_started = false;
        }
        mutex_unlock(&stream_mutex);
        lock();
        memset(dc_buf, 0, getSamplesSize());
        unlock();
    } else {
        // stream not allocated yet: started by the audio thread
        if (stream_hnd != SND_STREAM_INVALID && !stream_started) {
            snd_stream_start(stream_hnd, getSampleRate(), getChannels() - 1);
            stream_started = true;
        }
        mutex_unlock(&stream_mutex);
    }
}

void DCAudio::reset() {
    Audio::reset();
}

DCAudio::~DCAudio() {

    if (!available) {
        return;
    }

    available = false;
    thread->join();
    delete (thread);

    mutex_lock(&stream_mutex);
    if (stream_started) {
        snd_stream_stop(stream_hnd);
        stream_started = false;
    }
    snd_stream_destroy(stream_hnd);
    stream_hnd = SND_STREAM_INVALID;
    mutex_unlock(&stream_mutex);
    snd_stream_shutdown();
}
