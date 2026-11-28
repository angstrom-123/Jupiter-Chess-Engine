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

constexpr std::size_t MAX_SPLITS_PER_THREAD = 4;
constexpr std::size_t MAX_SPLIT_BLOCKS = MAX_SPLITS_PER_THREAD * DTS_MAX_THREADS;

using SplitBlockId = std::size_t;
constexpr SplitBlockId SPLIT_BLOCK_INVALID = SIZE_MAX;

struct SplitBlock {
    std::mutex lock{};
    TreeNode splitPoint;
    History history;
    SplitBlockId parent{SPLIT_BLOCK_INVALID};
    ThreadId createdBy{THREAD_ID_MAX};
};

class SplitBlockManager {
public:
    SplitBlockManager();
    SplitBlockId AllocateSplitBlock(ThreadId me, SplitBlockId parent, const History *_Nonnull history, const TreeNode *_Nonnull splitPoint);
    void FreeSplitBlock(SplitBlockId id);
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
