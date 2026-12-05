#pragma once
// Stop-and-wait delivery over a lossy link: one message in flight per peer,
// re-sent until the answer arrives or the tries run out. Time is passed in,
// so the logic runs on the PC. Use one Outbox and one Inbox per peer.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "TttMessages.h"

namespace tttlink {

// Guesses, to be measured on the boards: a unicast ESP-NOW round trip is a
// few milliseconds, so 100 ms leaves room for a node busy in a generation.
constexpr uint32_t kRetryMs = 100;
constexpr uint8_t kMaxTries = 5;

class Outbox {
public:
    // Start seq from a random value (esp_random()) so a rebooted sender is
    // not mistaken for a duplicate of its last message before the reboot.
    explicit Outbox(uint16_t firstSeq = 0) : nextSeq_(firstSeq) {}

    // Queues msg with a fresh seq. Returns false if a message is still in flight.
    template <typename T>
    bool post(const T& msg) {
        if (busy_) return false;
        len_ = encode(msg, nextSeq_, buf_, sizeof(buf_));
        seq_ = nextSeq_++;
        busy_ = true;
        tries_ = 0;
        failed_ = false;
        return len_ > 0;
    }

    // Call often. Returns true when buf()/len() should go on the air now:
    // at once after post(), then every kRetryMs, kMaxTries times in all.
    bool due(uint32_t nowMs) {
        if (!busy_) return false;
        if (tries_ > 0 && nowMs - sentAt_ < kRetryMs) return false;
        if (tries_ >= kMaxTries) {
            busy_ = false;
            failed_ = true;
            return false;
        }
        tries_++;
        sentAt_ = nowMs;
        return true;
    }

    // An answer (Ack or MoveReply) carrying this seq ends the wait.
    bool answered(uint16_t seq) {
        if (!busy_ || seq != seq_) return false;
        busy_ = false;
        return true;
    }

    void cancel() { busy_ = false; }
    bool busy() const { return busy_; }
    bool failed() const { return failed_; }   // last message ran out of tries
    uint16_t seq() const { return seq_; }
    uint8_t tries() const { return tries_; }
    const uint8_t* buf() const { return buf_; }
    size_t len() const { return len_; }

private:
    uint8_t buf_[kMaxMessage];
    size_t len_ = 0;
    uint16_t nextSeq_;
    uint16_t seq_ = 0;
    uint32_t sentAt_ = 0;
    uint8_t tries_ = 0;
    bool busy_ = false;
    bool failed_ = false;
};

// Remembers the last message from a peer and the answer sent to it. A retry
// (same seq) gets the same answer again without being acted on twice, which
// matters for moves: a second pick could differ when moves tie.
class Inbox {
public:
    // True if seq is a retry of the last message; then resend answer()/answerLen().
    bool isRepeat(uint16_t seq) const { return seen_ && seq == lastSeq_; }

    void remember(uint16_t seq, const uint8_t* answer, size_t len) {
        seen_ = true;
        lastSeq_ = seq;
        len_ = len <= sizeof(buf_) ? len : 0;
        memcpy(buf_, answer, len_);
    }

    void forget() { seen_ = false; }
    const uint8_t* answer() const { return buf_; }
    size_t answerLen() const { return len_; }

private:
    uint8_t buf_[kMaxMessage];
    size_t len_ = 0;
    uint16_t lastSeq_ = 0;
    bool seen_ = false;
};

}  // namespace tttlink
