#include "history.h"
#include "board/zobrist.h"
#include "util/instrumenter.h"

bool History::IsRepetition() const 
{
    JUPITER_TRACE();

    std::size_t n = m_History.Size();
    if (n <= 2)
        return false;

    // TODO: OPTIMISATION
    //       Might be better to iterate forwards through the buffer for cache.
    // TODO: OPTIMISATION
    //       Keep track of the last ply where an irreversible move was made like 
    //       a pawn push or capture and then only scan back to there. This will 
    //       need to be recovered when unmaking moves so it's a bit complicated.
    ZobristKey current = m_History[n - 1];
    for (int64_t i = n - 2; i >= 0; i--) {
        if (m_History[i] == current)
            return true;
    }
    return false;
}

void History::Push(ZobristKey hash)
{
    m_History.PushBack(hash);
}

void History::Pop()
{
    m_History.PopBack();
}
