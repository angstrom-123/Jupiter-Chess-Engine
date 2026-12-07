#pragma once 

#include "board/boardState.h"
#ifndef __clang__
    #include "util/nullables.h"
#endif

namespace fen {
    inline const char *START_POS = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

    void Parse(const char *_Nonnull fen, uint64_t *_Nullable fullMoveRes, BoardState& res);
};
