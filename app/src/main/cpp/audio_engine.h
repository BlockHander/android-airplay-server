#ifndef AUDIO_ENGINE_H
#define AUDIO_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* native audio engine: decodes, buffers and outputs audio; config can change while active */
typedef struct AudioEngine AudioEngine;

/* native -> UI log channel, opaque here (C++ type) */
typedef struct LogSink LogSink;

/* report device's native output sample rate + frames-per-burst (from AudioManager) to
 * oboe. its OpenSL ES backend (pre-AAudio devices) can't discover these itself and
 * needs them to size low-latency buffers; unused by AAudio backend. global, call before
 * creating engine.
 * see: https://github.com/google/oboe/blob/main/docs/GettingStarted.md#obtaining-optimal-latency */
void audio_engine_set_default_stream_values(int sampleRate, int framesPerBurst);

/* change engine config; any thread */
bool audio_engine_configure(AudioEngine *engine, int cushionMs, int percentilePct,
                            int oboeBufferFrames, bool forceSwAlac, bool forceSwAac,
                            bool realtimePriority, bool lowLatency, bool benchmarkLog);

/* sender volume as linear output gain, 1 = unity */
void audio_engine_set_client_gain(AudioEngine *engine, float gain);

/* configure real-time DSP (routing, mute, polarity, delay, loudness, EQ, bi-amp crossover) */
void audio_engine_configure_dsp(AudioEngine *engine, int channelMode,
                                bool muteLeft, bool muteRight,
                                bool invertLeft, bool invertRight,
                                int delayLeftUs, int delayRightUs,
                                bool loudnessEnabled, int loudnessRefDb,
                                bool eqEnabled, int eqPreampDb, const char *eqBands,
                                bool xoverEnabled, int xoverHz, int xoverSlopeDb,
                                bool xoverTweeterRight);

/* sender is switching audio formats */
void audio_engine_on_format(AudioEngine *engine, int ct, int spf);

/* active audio pipeline sample rate in Hz (44100 or 48000); 0 if engine is NULL */
int audio_engine_get_sample_rate(AudioEngine *engine);

/* current ISO 226 loudness attenuation being compensated in dB; 0 if engine is NULL */
float audio_engine_get_loudness_correction_db(AudioEngine *engine);

/* switch audio pipeline sample rate (only 44100 or 48000 accepted); returns false otherwise */
bool audio_engine_set_sample_rate(AudioEngine *engine, int sampleRate);

/* begin or resume playout; false if stream fails to open; idempotent */
bool audio_engine_start(AudioEngine *engine);

/* pause playout, releases audio output devices while paused; idempotent */
void audio_engine_pause(AudioEngine *engine);

/* refresh + copy packed debug struct into dst; false if engine NULL or dstLen too small */
bool audio_engine_get_debug(AudioEngine *engine, void *dst, size_t dstLen);

/* stop + destroy engine; no concurrent or later audio_engine_decode calls allowed */
void audio_engine_destroy(AudioEngine *engine);

/* decode + play one encoded airplay packet; not concurrent with audio_engine_destroy */
void audio_engine_decode(AudioEngine *engine, const uint8_t *data, int len, int ct, int64_t pts_ns);

#ifdef __cplusplus
}

#include <memory>

/* create engine; handle or NULL */
extern "C++" AudioEngine *audio_engine_create(std::shared_ptr<LogSink> log, int sampleRate,
                                              int channels);
#endif

#endif  // AUDIO_ENGINE_H
