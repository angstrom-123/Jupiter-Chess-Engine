#pragma once 

#include "board/history.h"
#include "datastructure/buffer.h"
#include "datastructure/circularStack.h"
#include "dts/history.h"
#include "dts/treeState.h"
#include "dts/types.h"
#include <mutex>

#ifndef __clang__ 
    #include "util/nullables.h"
#endif

struct SplitBlock {
    std::mutex lock{};

    // Full board state
    BoardState state{};
    History history{};

    // For managing the block
    ThreadId createdBy{THREAD_ID_MAX};
    SplitBlockId parent{SPLIT_BLOCK_ID_MAX};
    uint16_t ply{0};
    // A bit is set by each worker at this block and unset when they leave. Made it atomic so they 
    // don't need to lock the split block to do this kind of thing.
    std::atomic<uint64_t> workerBits{0}; // TODO: Does this need to be atomic?

    // Edited by workers as they search, splitPoint holds a/b and best score
    std::mutex moveLock{};
    TreeNode splitPoint{};
    Move bestMove{Move::Invalid()};
};

class SplitBlockManager {
public:
    SplitBlockManager();
    SplitBlockId AllocateSplitBlock(ThreadId thread, SplitBlockId parent, uint16_t ply,
            const BoardState *_Nonnull state, 
            const History *_Nonnull history, 
            const TreeNode *_Nonnull splitPoint);
    void FreeSplitBlock(SplitBlockId id);
    INLINE Move SelectMove(SplitBlockId id, const BoardState& state,  const Evaluator& eval, const HistoryTable& historyTable)
    {
        JUPITER_TRACE();
        m_SplitBlocks[id].moveLock.lock();
        Move move = m_SplitBlocks[id].splitPoint.moves.Stream(state, eval, historyTable);
        m_SplitBlocks[id].moveLock.unlock();
        return move;
    }
    INLINE SplitBlock *_Nonnull Acquire(SplitBlockId id)
    {
        JUPITER_TRACE();
        m_SplitBlocks[id].lock.lock();
        return &m_SplitBlocks[id];
    }
    INLINE void Release(SplitBlockId id)
    {
        JUPITER_TRACE();
        m_SplitBlocks[id].lock.unlock();
    }

private:
    std::mutex m_Lock;
    Buffer<SplitBlock, MAX_SPLIT_BLOCKS> m_SplitBlocks;
    CircularStack<std::size_t, MAX_SPLIT_BLOCKS> m_FreeList;
};
