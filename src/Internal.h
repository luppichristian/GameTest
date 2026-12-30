/*
MIT License

Copyright (c) 2026 Christian Luppi

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#pragma once

#include <stdio.h>
#include "GameTest.h"
#include "Platform.h"

// ===== Limits =====

#define GMT_MAX_FAILED_ASSERTIONS   1024
#define GMT_MAX_UNIQUE_ASSERTIONS   2048
#define GMT_MAX_DATA_RECORD_PAYLOAD 256  // Maximum payload bytes for a single Pin/Track entry.
#define GMT_KEY_COUNTER_SLOTS       512  // Hash-map slots for the per-frame sequential key counters.

// ===== Record File Format =====
//
// Layout:
//   [GMT_FileHeader]
//   N × tagged record:
//   TAG_INPUT  (0x01) → GMT_RawInputRecord
//     TAG_SIGNAL (0x02) → GMT_RawSignalRecord
//   TAG_END (0xFF)       → (no body)
//
// All multi-byte integers are little-endian.

#define GMT_RECORD_MAGIC   0x5447u  // 'GT' in memory (little-endian)
#define GMT_RECORD_VERSION 0u

#define GMT_RECORD_TAG_INPUT  ((uint8_t)0x01)
#define GMT_RECORD_TAG_SIGNAL ((uint8_t)0x02)
#define GMT_RECORD_TAG_PIN    ((uint8_t)0x03)
#define GMT_RECORD_TAG_TRACK  ((uint8_t)0x04)
#define GMT_RECORD_TAG_END    ((uint8_t)0xFF)

// Fixed-size file header written at the start of every test file.
#pragma pack(push, 1)
typedef struct GMT_FileHeader {
  uint16_t magic;
  uint16_t version;
} GMT_FileHeader;

// Body of a TAG_INPUT record (written without the tag byte).
typedef struct GMT_RawInputRecord {
  double timestamp;  // Seconds since start of recording.
  GMT_InputState input;
} GMT_RawInputRecord;

// Body of a TAG_SIGNAL record (written without the tag byte).
typedef struct GMT_RawSignalRecord {
  double timestamp;  // Seconds since start of recording.
  int32_t signal_id;
} GMT_RawSignalRecord;

// Header of a TAG_PIN / TAG_TRACK record (variable-length payload follows immediately).
typedef struct GMT_RawDataRecordHeader {
  uint32_t key;    // User-supplied key.
  uint32_t index;  // Sequential call index for this key within the current frame.
  uint32_t size;   // Byte length of the payload that follows.
} GMT_RawDataRecordHeader;
#pragma pack(pop)

// ===== File metrics (used for logging after load/before close) =====

typedef struct GMT_FileMetrics {
  long file_size_bytes;  // File size in bytes (RECORD: incl. pending TAG_END; REPLAY: 0)
  size_t input_count;    // Number of input records (RECORD: estimated from file size)
  size_t signal_count;   // Number of signal records (RECORD: not tracked, always 0)
  size_t pin_count;      // Number of pin records
  size_t track_count;    // Number of track records
  double duration;       // Recording length in seconds
  double input_density;  // Input records per second
  uint64_t frame_count;  // Frames processed (RECORD only; 0 for REPLAY)
} GMT_FileMetrics;

// ===== In-memory decoded records (used during REPLAY) =====

// Decoded entry for a TAG_PIN or TAG_TRACK record.
typedef struct GMT_DecodedDataRecord {
  uint32_t key;
  uint32_t index;
  uint32_t size;
  uint8_t data[GMT_MAX_DATA_RECORD_PAYLOAD];
} GMT_DecodedDataRecord;

// ===== Per-frame sequential key counter =====
//
// Tracks how many times each key has been seen in the current frame so that
// repeated calls with the same key can be matched sequentially (call 0 → entry 0,
// call 1 → entry 1, …).  Reset by GMT_Update_ and GMT_Reset_.

typedef struct GMT_KeyCounter {
  unsigned int keys[GMT_KEY_COUNTER_SLOTS];
  unsigned int counts[GMT_KEY_COUNTER_SLOTS];
  bool occupied[GMT_KEY_COUNTER_SLOTS];
} GMT_KeyCounter;

// Returns the current sequential index for key and increments it.
// Must be called with the mutex held.
static inline unsigned int GMT_KeyCounter_Next(GMT_KeyCounter* kc, unsigned int key) {
  unsigned int slot = key % (unsigned int)GMT_KEY_COUNTER_SLOTS;
  for (unsigned int i = 0; i < (unsigned int)GMT_KEY_COUNTER_SLOTS; i++) {
    unsigned int s = (slot + i) % (unsigned int)GMT_KEY_COUNTER_SLOTS;
    if (!kc->occupied[s]) {
      kc->keys[s] = key;
      kc->counts[s] = 1;
      kc->occupied[s] = true;
      return 0;
    }
    if (kc->keys[s] == key) return kc->counts[s]++;
  }
  return 0;  // Counter table full; saturate.
}

static inline void GMT_KeyCounter_Reset(GMT_KeyCounter* kc) {
  memset(kc, 0, sizeof(*kc));
}

typedef struct GMT_DecodedInput {
  double timestamp;  // Seconds since start of recording.
  GMT_InputState input;
} GMT_DecodedInput;

typedef struct GMT_DecodedSignal {
  double timestamp;  // Seconds since start of recording.
  int32_t signal_id;
} GMT_DecodedSignal;

// ===== Global framework state =====

typedef struct GMT_State {
  bool initialized;
  GMT_Mode mode;

  // Shallow copy of the user's GMT_Setup provided to GMT_Init.
  // Pointers inside (test_path, work_dir, directory_mappings) should remain
  // valid for the lifetime of the framework.
  GMT_Setup setup;

  // Non-NULL for application-managed input, including native Wayland.
  GMT_InputCallback input_callback;
  GMT_InputState polled_input;

  // ----- Failed assertions -----
  GMT_Assertion failed_assertions[GMT_MAX_FAILED_ASSERTIONS];
  size_t failed_assertion_count;
  // Running count of assertion failures this run (reset by GMT_Reset).
  int assertion_fire_count;
  // Total number of GMT_Assert_ calls (pass + fail) this run.
  size_t total_assertion_count;
  // Number of distinct call-site locations seen this run.
  size_t unique_assertion_count;
  // Open-addressing hash set used to track unique assertion call sites.
  int seen_assertion_hashes[GMT_MAX_UNIQUE_ASSERTIONS];
  bool seen_assertion_occupied[GMT_MAX_UNIQUE_ASSERTIONS];
  bool test_failed;

  // ----- Runtime -----
  // Monotonically increasing counter incremented by each GMT_Update call.
  uint64_t frame_index;

  // ----- Timing -----
  // Platform time (seconds) when recording or replay started.
  // Used as the epoch for all recorded timestamps.
  double record_start_time;
  // Accumulated time (seconds) spent waiting for sync signals during replay.
  // Subtracted from elapsed wall-clock time to produce the effective replay time.
  double replay_time_offset;
  // Platform time when the current signal wait began (used to compute offset on unblock).
  double signal_wait_start;

  // ----- RECORD mode -----
  FILE* record_file;  // Open for streaming write while recording.

  // Previous input state written to disk; used to skip duplicate frames.
  GMT_InputState record_prev_input;
  // Exact count of input records written during this recording session.
  size_t record_input_count;
  // Exact count of signal records written during this recording session.
  size_t record_signal_count;
  // Exact count of pin records written during this recording session.
  size_t record_pin_count;
  // Exact count of track records written during this recording session.
  size_t record_track_count;

  // ----- REPLAY mode -----
  GMT_DecodedInput* replay_inputs;
  size_t replay_input_count;
  size_t replay_input_cursor;  // Index of next input record to inject.

  GMT_DecodedSignal* replay_signals;
  size_t replay_signal_count;
  size_t replay_signal_cursor;  // Index of next expected signal.

  // Previous per-frame input state, used to compute deltas for injection.
  GMT_InputState replay_prev_input;

  // ----- PIN replay data -----
  GMT_DecodedDataRecord* replay_pins;
  size_t replay_pin_count;

  // ----- TRACK replay data -----
  GMT_DecodedDataRecord* replay_tracks;
  size_t replay_track_count;

  // Per-key sequential counters; reset at the start of each frame (GMT_Update_) and on GMT_Reset_.
  GMT_KeyCounter pin_counter;
  GMT_KeyCounter track_counter;

  // Current replayed input state for this frame.  Updated by InjectInput each
  // frame and read by the hooked Win32 input functions (GetAsyncKeyState etc.)
  // so that polling-based games see the replayed state instead of real hardware.
  GMT_InputState replay_current_input;

  // True while live application events and hardware polls should be suppressed.
  bool replay_hooks_active;

  // Whether replay is blocked waiting for a game-side sync signal.
  bool waiting_for_signal;
  int32_t waiting_signal_id;

} GMT_State;

// Defined in GameTest.c.
extern GMT_State g_gmt;
