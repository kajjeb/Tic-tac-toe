// ESP-NOW message tests: byte layouts, decode checks, and retries over a
// simulated lossy link. No radio, no hardware.
#include <TicTacToe.h>
#include <TttLink.h>
#include <unity.h>

using namespace tttlink;

void setUp() {}
void tearDown() {}

static_assert(uint8_t(Game::XWins) == ttt::kXWins && uint8_t(Game::OWins) == ttt::kOWins &&
              uint8_t(Game::Draw) == ttt::kDraw && uint8_t(Game::Playing) == ttt::kPlaying,
              "Game must match ttt::Status so the gateway can copy it");

static MoveRequest openingRequest() {
    MoveRequest r = {};
    r.gameId = 7;
    r.ply = 0;
    r.you = 1;
    r.game = 0;
    return r;
}

// --- Layout ----------------------------------------------------------------------

static void test_move_request_bytes_are_fixed() {
    MoveRequest r = openingRequest();
    r.gameId = 0x1234;
    r.ply = 1;
    r.you = -1;
    r.board[4] = 1;
    uint8_t buf[kMaxPayload];
    TEST_ASSERT_EQUAL(19, encode(r, 0xBEEF, buf, sizeof(buf)));
    const uint8_t expect[19] = {0x54, 1, 1, 0xEF, 0xBE, 0x34, 0x12, 1, 0xFF, 0,
                                0, 0, 0, 0, 1, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expect, buf, 19);
}

static void test_every_message_round_trips() {
    uint8_t buf[kMaxPayload];
    StatusReport s = {};
    s.mode = 0; s.phase = 2; memcpy(s.name, "Vegeta", 6);
    s.generation = 123456; s.defence = 9876; s.randomScore = 912; s.uptimeS = 3600; s.freeHeapKb = 250;
    size_t n = encode(s, 9, buf, sizeof(buf));
    StatusReport s2;
    TEST_ASSERT_TRUE(decode(buf, n, s2));
    TEST_ASSERT_EQUAL_UINT32(123456, s2.generation);
    TEST_ASSERT_EQUAL_UINT16(9876, s2.defence);
    TEST_ASSERT_EQUAL_STRING_LEN("Vegeta", s2.name, 6);
    TEST_ASSERT_EQUAL_UINT16(9, s2.h.seq);

    ModeCommand m = {};
    m.mode = 0; m.tournamentId = 3; m.tick = 42; m.hasSummary = 1;
    m.games = 50; m.wins = 20; m.draws = 25; m.losses = 5; m.rank = 1;
    n = encode(m, 1, buf, sizeof(buf));
    ModeCommand m2;
    TEST_ASSERT_TRUE(decode(buf, n, m2));
    TEST_ASSERT_EQUAL_UINT16(25, m2.draws);
    TEST_ASSERT_EQUAL_UINT32(42, m2.tick);

    Ack a = {};
    a.ackSeq = 77; a.ackType = uint8_t(Type::MoveReply); a.code = 0; a.game = 1; a.nextTurn = 0;
    n = encode(a, 2, buf, sizeof(buf));
    Ack a2;
    TEST_ASSERT_TRUE(decode(buf, n, a2));
    TEST_ASSERT_EQUAL_UINT16(77, a2.ackSeq);
}

static void test_encode_refuses_a_small_buffer() {
    uint8_t buf[10];
    TEST_ASSERT_EQUAL(0, encode(openingRequest(), 1, buf, sizeof(buf)));
}

// --- Decode checks -------------------------------------------------------------------

static void test_decode_drops_foreign_and_malformed_packets() {
    uint8_t buf[kMaxPayload];
    size_t n = encode(openingRequest(), 1, buf, sizeof(buf));
    MoveRequest r;
    MoveReply wrongType;
    TEST_ASSERT_TRUE(decode(buf, n, r));
    TEST_ASSERT_FALSE(decode(buf, n - 1, r));        // truncated
    TEST_ASSERT_FALSE(decode(buf, n, wrongType));     // other type
    buf[0] = 0x00;
    TEST_ASSERT_FALSE(decode(buf, n, r));             // other project
    buf[0] = kMagic; buf[1] = kVersion + 1;
    TEST_ASSERT_FALSE(decode(buf, n, r));             // other protocol version
}

static void test_decode_checks_the_board() {
    uint8_t buf[kMaxPayload];
    MoveRequest r = openingRequest(), out;
    r.board[0] = 2;                                   // not a piece
    TEST_ASSERT_FALSE(decode(buf, encode(r, 1, buf, sizeof(buf)), out));
    r = openingRequest();
    r.you = -1;                                       // O asked to open
    TEST_ASSERT_FALSE(decode(buf, encode(r, 1, buf, sizeof(buf)), out));
    r = openingRequest();
    r.board[0] = -1; r.ply = 1;                       // O moved first
    TEST_ASSERT_FALSE(decode(buf, encode(r, 1, buf, sizeof(buf)), out));
    r = openingRequest();
    r.board[0] = 1; r.ply = 2;                        // ply disagrees with the board
    TEST_ASSERT_FALSE(decode(buf, encode(r, 1, buf, sizeof(buf)), out));
    // End-of-game notice: X won on the top row, sent to O too.
    r = openingRequest();
    int8_t won[9] = {1, 1, 1, -1, -1, 0, 0, 0, 0};
    memcpy(r.board, won, 9); r.ply = 5; r.you = -1; r.game = uint8_t(Game::XWins);
    TEST_ASSERT_TRUE(decode(buf, encode(r, 1, buf, sizeof(buf)), out));
}

static void test_decode_checks_ranges() {
    uint8_t buf[kMaxPayload];
    MoveReply mv = {};
    mv.cell = 9;
    MoveReply mvOut;
    TEST_ASSERT_FALSE(decode(buf, encode(mv, 1, buf, sizeof(buf)), mvOut));
    StatusReport s = {};
    s.defence = 10001;
    StatusReport sOut;
    TEST_ASSERT_FALSE(decode(buf, encode(s, 1, buf, sizeof(buf)), sOut));
    ModeCommand m = {};
    m.mode = 2;
    ModeCommand mOut;
    TEST_ASSERT_FALSE(decode(buf, encode(m, 1, buf, sizeof(buf)), mOut));
}

// --- Outbox and Inbox ---------------------------------------------------------------

static void test_outbox_retries_then_gives_up() {
    Outbox o(100);
    TEST_ASSERT_TRUE(o.post(openingRequest()));
    TEST_ASSERT_FALSE(o.post(openingRequest()));      // one in flight at a time
    uint32_t t = 0;
    int sends = 0;
    for (; t < 10 * kRetryMs; t += 10)
        if (o.due(t)) sends++;
    TEST_ASSERT_EQUAL(kMaxTries, sends);
    TEST_ASSERT_TRUE(o.failed());
    TEST_ASSERT_FALSE(o.busy());
    TEST_ASSERT_TRUE(o.post(openingRequest()));       // free again, next seq
    TEST_ASSERT_EQUAL_UINT16(101, o.seq());
}

static void test_outbox_stops_on_answer_with_matching_seq_only() {
    Outbox o(0xFFFF);                                  // seq wraps
    o.post(openingRequest());
    TEST_ASSERT_TRUE(o.due(0));
    TEST_ASSERT_FALSE(o.due(kRetryMs - 1));
    TEST_ASSERT_FALSE(o.answered(0x0000));
    TEST_ASSERT_TRUE(o.answered(0xFFFF));
    TEST_ASSERT_FALSE(o.due(10 * kRetryMs));
    TEST_ASSERT_FALSE(o.failed());
    o.post(openingRequest());
    TEST_ASSERT_EQUAL_UINT16(0, o.seq());
}

static void test_inbox_replays_the_same_answer() {
    Inbox in;
    TEST_ASSERT_FALSE(in.isRepeat(5));
    const uint8_t reply[3] = {1, 2, 3};
    in.remember(5, reply, 3);
    TEST_ASSERT_TRUE(in.isRepeat(5));
    TEST_ASSERT_FALSE(in.isRepeat(6));
    TEST_ASSERT_EQUAL(3, in.answerLen());
    TEST_ASSERT_EQUAL_UINT8_ARRAY(reply, in.answer(), 3);
}

// --- A whole game over a lossy link -------------------------------------------------
// Gateway and two nodes, every 3rd, 4th or 5th packet lost. Checks that each move is
// played exactly once and both sides agree on the result.

namespace sim {
struct Packet { int from, to; uint8_t buf[kMaxPayload]; size_t len; };
Packet queue[64];
int head, tail, sent, lossEvery;

void send(int from, int to, const uint8_t* b, size_t n) {
    if (++sent % lossEvery == 0) return;              // lost
    Packet& p = queue[tail++ % 64];
    p.from = from; p.to = to; memcpy(p.buf, b, n); p.len = n;
}

struct Node {
    int id;                    // 1 or 2; the gateway is 0
    Outbox out{uint16_t(id * 1000)};
    Inbox in;                  // requests from the gateway
    int movesChosen = 0;
    uint8_t lastGame = 0;      // from the gateway's acks and end notices
    explicit Node(int i) : id(i), out(uint16_t(i * 1000)) {}

    void receive(const uint8_t* b, size_t n) {
        Header h;
        if (!peekHeader(b, n, h)) return;
        MoveRequest r;
        Ack a;
        if (decode(b, n, r)) {
            if (in.isRepeat(h.seq)) { send(id, 0, in.answer(), in.answerLen()); return; }
            uint8_t ans[kMaxMessage];
            size_t len;
            out.cancel();                              // a new request confirms our last reply
            if (r.game == 0) {
                MoveReply mv = {};
                mv.reqSeq = h.seq; mv.gameId = r.gameId; mv.ply = r.ply;
                for (mv.cell = 0; r.board[mv.cell] != 0; mv.cell++) {}
                movesChosen++;
                TEST_ASSERT_TRUE(out.post(mv));                          // retried until the gateway's Ack
                len = out.len(); memcpy(ans, out.buf(), len);
            } else {
                lastGame = r.game;
                Ack ack = {};
                ack.ackSeq = h.seq; ack.ackType = h.type; ack.game = r.game;
                len = encode(ack, 0, ans, sizeof(ans));
                send(id, 0, ans, len);
            }
            in.remember(h.seq, ans, len);
        } else if (decode(b, n, a)) {
            if (out.answered(a.ackSeq)) lastGame = a.game;
        }
    }
    void tick(uint32_t now) { if (out.due(now)) send(id, 0, out.buf(), out.len()); }
};

struct Gateway {
    Outbox out[3] = {Outbox(1), Outbox(1), Outbox(1)};
    Inbox in[3];
    int8_t board[9] = {0};
    int ply = 0;
    int movesApplied = 0;
    int endAcks = 0;
    uint8_t result = 0;

    int toMove() const { return ply % 2 == 0 ? 1 : 2; }   // node 1 plays X
    MoveRequest request(int node) const {
        MoveRequest r = {};
        r.gameId = 1; r.ply = uint8_t(ply); r.you = node == 1 ? 1 : -1; r.game = result;
        memcpy(r.board, board, 9);
        return r;
    }
    void start() { out[1].post(request(1)); }

    void receive(int from, const uint8_t* b, size_t n) {
        Header h;
        if (!peekHeader(b, n, h)) return;
        MoveReply mv;
        Ack a;
        if (decode(b, n, mv)) {
            if (in[from].isRepeat(h.seq)) { send(0, from, in[from].answer(), in[from].answerLen()); return; }
            out[from].answered(mv.reqSeq);
            Ack ack = {};
            ack.ackSeq = h.seq; ack.ackType = h.type;
            if (from != toMove() || mv.ply != ply || board[mv.cell] != 0) {
                ack.code = uint8_t(AckCode::Stale);
            } else {
                board[mv.cell] = from == 1 ? 1 : -1;
                ply++;
                movesApplied++;
                result = uint8_t(ttt::status(board));
            }
            ack.game = result;
            ack.nextTurn = result ? 0 : (toMove() == 1 ? 1 : -1);
            uint8_t ans[kMaxMessage];
            size_t len = encode(ack, 0, ans, sizeof(ans));
            in[from].remember(h.seq, ans, len);
            send(0, from, ans, len);
            if (ack.code == 0) {
                if (result == 0) out[toMove()].post(request(toMove()));
                else for (int i = 1; i <= 2; i++) { out[i].cancel(); out[i].post(request(i)); }
            }
        } else if (decode(b, n, a)) {
            if (out[from].answered(a.ackSeq) && a.ackType == uint8_t(Type::MoveRequest)) endAcks++;
        }
    }
    void tick(uint32_t now) {
        for (int i = 1; i <= 2; i++) if (out[i].due(now)) send(0, i, out[i].buf(), out[i].len());
    }
};
}  // namespace sim

static void playLossyGame(int every) {
    using namespace sim;
    head = tail = sent = 0;
    lossEvery = every;
    Gateway gw;
    Node n1(1), n2(2);
    Node* nodes[3] = {nullptr, &n1, &n2};
    gw.start();
    for (uint32_t t = 0; t < 20000; t += 10) {
        gw.tick(t); n1.tick(t); n2.tick(t);
        while (head != tail) {
            Packet p = queue[head++ % 64];
            if (p.to == 0) {
                gw.receive(p.from, p.buf, p.len);   // ESP-NOW gives the sender's MAC
            } else {
                nodes[p.to]->receive(p.buf, p.len);
            }
        }
    }
    // First-empty-cell players: X takes 0, O 1, X 2, O 3, X 4, O 5, X 6 wins the diagonal.
    TEST_ASSERT_EQUAL_UINT8(uint8_t(Game::XWins), gw.result);
    TEST_ASSERT_EQUAL(7, gw.movesApplied);
    TEST_ASSERT_EQUAL(gw.movesApplied, n1.movesChosen + n2.movesChosen);   // no move played twice
    TEST_ASSERT_EQUAL(2, gw.endAcks);
    TEST_ASSERT_EQUAL_UINT8(gw.result, n1.lastGame);
    TEST_ASSERT_EQUAL_UINT8(gw.result, n2.lastGame);
    TEST_ASSERT_TRUE(sent > 7 + 7 + 4);               // retries did happen
}

static void test_a_game_survives_packet_loss() {
    for (int every = 3; every <= 5; every++) playLossyGame(every);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_move_request_bytes_are_fixed);
    RUN_TEST(test_every_message_round_trips);
    RUN_TEST(test_encode_refuses_a_small_buffer);
    RUN_TEST(test_decode_drops_foreign_and_malformed_packets);
    RUN_TEST(test_decode_checks_the_board);
    RUN_TEST(test_decode_checks_ranges);
    RUN_TEST(test_outbox_retries_then_gives_up);
    RUN_TEST(test_outbox_stops_on_answer_with_matching_seq_only);
    RUN_TEST(test_inbox_replays_the_same_answer);
    RUN_TEST(test_a_game_survives_packet_loss);
    return UNITY_END();
}
