#pragma once 

#include "board/zobrist.h"
#include "datastructure/buffer.h"

class History {
public:
    bool IsRepetition() const;
    void Push(ZobristKey hash);
    void Pop();

private:
    Buffer<ZobristKey, 512> m_History;
    uint16_t m_LastIrreversiblePly{0};
};
