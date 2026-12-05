#include "Match.h"

#include <string.h>

namespace gwui {

const uint8_t Match::kLines[8][3] = {{0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6},
                                     {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6}};

Match::Match(const char* nameA, const char* nameB) : gameId_(0), wins_{0, 0}, draws_(0), finished_(0) {
    setName(0, nameA);
    setName(1, nameB);
    memset(board_, 0, sizeof board_);
    toMove_ = 1;
    status_ = ttt::kPlaying;
    ply_ = 0;
    lastMove_ = -1;
}

void Match::setName(int player, const char* name) {
    strncpy(names_[player], name, sizeof names_[player] - 1);
    names_[player][sizeof names_[player] - 1] = 0;
}

void Match::newGame() {
    memset(board_, 0, sizeof board_);
    toMove_ = 1;
    status_ = ttt::kPlaying;
    ply_ = 0;
    lastMove_ = -1;
    gameId_++;
}

Match::MoveResult Match::play(int cell) {
    if (status_ != ttt::kPlaying) return kGameOver;
    if (cell < 0 || cell > 8) return kOutOfRange;
    if (board_[cell] != 0) return kOccupied;
    board_[cell] = toMove_;
    lastMove_ = cell;
    ply_++;
    toMove_ = -toMove_;
    status_ = ttt::status(board_);
    if (status_ != ttt::kPlaying) {
        finished_++;
        if (status_ == ttt::kDraw) draws_++;
        else wins_[playerOf(status_ == ttt::kXWins ? 1 : -1)]++;
    }
    return kOk;
}

int Match::winLine() const {
    for (int i = 0; i < 8; i++) {
        int8_t a = board_[kLines[i][0]];
        if (a != 0 && a == board_[kLines[i][1]] && a == board_[kLines[i][2]]) return i;
    }
    return -1;
}

}  // namespace gwui
