#include "splitBlock.h"
#include <cstring>
#include "util/assertion.h"

SplitBlockManager::SplitBlockManager()
{
    JUPITER_TRACE();

    for (SplitBlockId i = 0; i < MAX_SPLIT_BLOCKS; i++)
        m_FreeList.Push(i);
}

SplitBlockId SplitBlockManager::AllocateSplitBlock(ThreadId thread, SplitBlockId parent, uint16_t ply,
        const BoardState *_Nonnull state, 
        const History *_Nonnull history, 
        const TreeNode *_Nonnull splitPoint)
{
    JUPITER_TRACE();

    m_Lock.lock();

    SplitBlockId id = SPLIT_BLOCK_ID_MAX;

    if (m_FreeList.Size() > 0) {
        SplitBlockId id = m_FreeList.Top();
        m_FreeList.Pop();

        SplitBlock& sb = m_SplitBlocks[id];
        sb.lock.lock();

        sb.createdBy = thread;
        sb.parent = parent;
        sb.ply = ply;
        sb.workerBits = 1ull << thread;

        // TODO: Optimisation:
        //       Some of these are quite small so it might be better to copy them by hand rather 
        //       than using memcpy. Needs testing.
        std::memcpy(reinterpret_cast<void *>(&sb.state), state, sizeof(BoardState));
        std::memcpy(reinterpret_cast<void *>(&sb.splitPoint), splitPoint, sizeof(TreeNode));
        std::memcpy(reinterpret_cast<void *>(&sb.history), history, sizeof(History));

        sb.lock.unlock();
    }

    m_Lock.unlock();

    return id;
}

void SplitBlockManager::FreeSplitBlock(SplitBlockId id)
{
    JUPITER_TRACE();

    m_Lock.lock();

    ASSERT(m_SplitBlocks[id].workerBits.load(std::memory_order_acquire) == 0);
    ASSERT(!m_FreeList.Contains(id))
    m_FreeList.Push(id);

    m_Lock.unlock();
}
