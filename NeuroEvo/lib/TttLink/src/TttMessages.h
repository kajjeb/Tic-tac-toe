#pragma once
// Tic-Tac-Toe messages between the gateway and the player nodes, as packed
// little-endian structs. Hardware-free: the firmware hands the bytes to
// esp_now_send() and passes received bytes to decode(). Spec: doc/espnow-protocol.md.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace tttlink {

constexpr uint8_t kMagic = 0x54;     // 'T': drops stray ESP-NOW traffic from other projects
constexpr uint8_t kVersion = 1;      // bump when any layout or meaning below changes
constexpr size_t kMaxPayload = 250;  // ESP-NOW v1 limit

enum class Type : uint8_t {
    MoveRequest = 1,   // gateway -> node: board; reply with a move if the game is on
    MoveReply = 2,     // node -> gateway: chosen cell
    StatusReport = 3,  // node -> gateway: training progress
    ModeCommand = 4,   // gateway -> node: train or play, plus tournament summary
    Ack = 5,           // either way: confirms a message by its sequence number
};

enum class Mode : uint8_t { Train = 0, Play = 1 };

// Same values as ttt::Status, so the gateway can copy ttt::status() straight in.
enum class Game : uint8_t { Playing = 0, XWins = 1, OWins = 2, Draw = 3 };

enum class AckCode : uint8_t {
    Ok = 0,
    IllegalMove = 1,  // move refused: cell taken or out of range
    Stale = 2,        // refers to another game or move number
    WrongMode = 3,    // e.g. a move reply while the gateway is not running a game
};

#pragma pack(push, 1)

// Starts every message. seq counts per sender and is reused unchanged on a
// retry, so the receiver can spot duplicates.
struct Header {
    uint8_t magic;
    uint8_t version;
    uint8_t type;
    uint16_t seq;
};

// Sent to the node whose turn it is (game == Playing: reply with MoveReply).
// Also sent to both nodes when a game ends (game != Playing: reply with Ack);
// a gateway setting can turn that notice off (spec: end-of-game messages).
struct MoveRequest {
    Header h;
    uint16_t gameId;   // counts up per game, wraps
    uint8_t ply;       // pieces already on the board, 0..9
    int8_t you;        // +1 = you play X, -1 = you play O
    uint8_t game;      // Game
    int8_t board[9];   // +1 X, -1 O, 0 empty; same encoding as lib/TicTacToe
};

struct MoveReply {
    Header h;
    uint16_t reqSeq;   // seq of the MoveRequest answered: ends the gateway's retries
    uint16_t gameId;   // copied from the request
    uint8_t ply;       // copied from the request
    uint8_t cell;      // 0..8, row-major
};

struct StatusReport {
    Header h;
    uint8_t mode;          // Mode the node is in now
    uint8_t phase;         // curriculum phase, 1 or 2
    char name[12];         // e.g. "Vegeta"; NUL-padded, not necessarily terminated
    uint32_t generation;
    uint16_t defence;      // champion's defence score, 0..10000
    uint16_t randomScore;  // champion's score vs random, 0..1000 (0 in phase 1)
    uint32_t uptimeS;
    uint16_t freeHeapKb;
};

struct ModeCommand {
    Header h;
    uint8_t mode;          // Mode to switch to
    uint16_t tournamentId;
    uint32_t tick;         // gateway's tick counter, for logs
    // Filled when a tournament ends (mode back to Train); otherwise zero.
    // A gateway setting can leave it out (spec: end-of-tournament messages).
    uint8_t hasSummary;
    uint16_t games, wins, draws, losses;
    uint8_t rank;          // 1 = best win percentage
};

struct Ack {
    Header h;
    uint16_t ackSeq;   // seq of the message being confirmed
    uint8_t ackType;   // its Type
    uint8_t code;      // AckCode
    // Only meaningful when confirming a MoveReply: the game after that move.
    uint8_t game;      // Game
    int8_t nextTurn;   // +1 X, -1 O, 0 when the game is over
};

#pragma pack(pop)

static_assert(sizeof(Header) == 5, "layout is part of the protocol");
static_assert(sizeof(MoveRequest) == 19, "layout is part of the protocol");
static_assert(sizeof(MoveReply) == 11, "layout is part of the protocol");
static_assert(sizeof(StatusReport) == 33, "layout is part of the protocol");
static_assert(sizeof(ModeCommand) == 22, "layout is part of the protocol");
static_assert(sizeof(Ack) == 11, "layout is part of the protocol");

constexpr size_t kMaxMessage = sizeof(StatusReport);
static_assert(kMaxMessage <= kMaxPayload, "every message must fit one ESP-NOW packet");

template <typename T> struct TypeOf;
template <> struct TypeOf<MoveRequest> { static constexpr Type value = Type::MoveRequest; };
template <> struct TypeOf<MoveReply> { static constexpr Type value = Type::MoveReply; };
template <> struct TypeOf<StatusReport> { static constexpr Type value = Type::StatusReport; };
template <> struct TypeOf<ModeCommand> { static constexpr Type value = Type::ModeCommand; };
template <> struct TypeOf<Ack> { static constexpr Type value = Type::Ack; };

// Fills the header and copies the message into buf. Returns the byte count,
// or 0 if buf is too small.
template <typename T>
size_t encode(T msg, uint16_t seq, uint8_t* buf, size_t cap) {
    if (cap < sizeof(T)) return 0;
    msg.h.magic = kMagic;
    msg.h.version = kVersion;
    msg.h.type = static_cast<uint8_t>(TypeOf<T>::value);
    msg.h.seq = seq;
    memcpy(buf, &msg, sizeof(T));
    return sizeof(T);
}

// Reads the header only. Returns false for foreign or other-version packets,
// which the firmware should drop silently.
inline bool peekHeader(const uint8_t* buf, size_t len, Header& h) {
    if (len < sizeof(Header)) return false;
    memcpy(&h, buf, sizeof(Header));
    return h.magic == kMagic && h.version == kVersion;
}

namespace detail {
inline bool validBoard(const int8_t* b) {
    for (int i = 0; i < 9; i++)
        if (b[i] < -1 || b[i] > 1) return false;
    return true;
}
inline bool valid(const MoveRequest& m) {
    if (m.ply > 9 || (m.you != 1 && m.you != -1) || m.game > 3 || !validBoard(m.board)) return false;
    int x = 0, o = 0;
    for (int i = 0; i < 9; i++) { x += m.board[i] == 1; o += m.board[i] == -1; }
    if (x + o != m.ply || x - o < 0 || x - o > 1) return false;   // X moves first
    if (m.game != static_cast<uint8_t>(Game::Playing)) return true;
    // A move request goes to the side to move, onto a board with room left.
    return m.ply < 9 && m.you == (x == o ? 1 : -1);
}
inline bool valid(const MoveReply& m) { return m.ply < 9 && m.cell < 9; }
inline bool valid(const StatusReport& m) { return m.mode <= 1 && m.defence <= 10000 && m.randomScore <= 1000; }
inline bool valid(const ModeCommand& m) { return m.mode <= 1 && m.hasSummary <= 1; }
inline bool valid(const Ack& m) {
    return m.ackType >= 1 && m.ackType <= 5 && m.code <= 3 && m.game <= 3 && m.nextTurn >= -1 && m.nextTurn <= 1;
}
}  // namespace detail

// Copies buf into msg if it is a well-formed message of type T: right magic,
// version, type, exact length and fields in range.
template <typename T>
bool decode(const uint8_t* buf, size_t len, T& msg) {
    Header h;
    if (len != sizeof(T) || !peekHeader(buf, len, h)) return false;
    if (h.type != static_cast<uint8_t>(TypeOf<T>::value)) return false;
    memcpy(&msg, buf, sizeof(T));
    return detail::valid(msg);
}

}  // namespace tttlink
