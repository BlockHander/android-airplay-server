#ifndef AP2_BUFFERED_RX_H
#define AP2_BUFFERED_RX_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct AudioEngine;

/* Start a TCP listener for an AirPlay 2 buffered audio stream (type 103).
 * Sets *out_port to the bound TCP dataPort on success. Returns 0 on success, -1 on error. */
int ap2_buffered_rx_start(struct AudioEngine *engine,
                          const uint8_t *shk, size_t shk_len,
                          int ct, int spf, int sample_rate,
                          uint16_t *out_port);

/* Stop any active buffered TCP stream receiver and join its thread. */
void ap2_buffered_rx_stop(void);

/* Pause (playing == 0) or resume (playing != 0) buffered playback immediately. */
void ap2_buffered_rx_set_rate(int playing);

/* Handle immediate FLUSHBUFFERED: pause audio output right away, drop queued/incoming
 * packets up to until_seq/until_ts (when provided), and re-anchor on the next packet. */
void ap2_buffered_rx_flush(int has_until_seq, uint32_t until_seq,
                           int has_until_ts, uint32_t until_ts);

#ifdef __cplusplus
}
#endif

#endif  /* AP2_BUFFERED_RX_H */
