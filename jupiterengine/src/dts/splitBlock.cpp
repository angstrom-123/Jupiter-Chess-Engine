#include "splitBlock.h"
#include <cstring>

SplitBlockManager::SplitBlockManager()
{
    JUPITER_TRACE();

    for (SplitBlockId i = 0; i < MAX_SPLIT_BLOCKS; i++)
        m_FreeList.Push(i);
}

SplitBlockId SplitBlockManager::AllocateSplitBlock(ThreadId me, SplitBlockId parent, const History *_Nonnull history, const TreeNode *_Nonnull splitPoint)
{
    JUPITER_TRACE();

    m_Lock.lock();

    SplitBlockId id = SPLIT_BLOCK_INVALID;

    if (m_FreeList.Size() > 0) {
        SplitBlockId id = m_FreeList.Top();
        m_FreeList.Pop();

        SplitBlock& sb = m_SplitBlocks[id];
        sb.lock.lock();

        sb.createdBy = me;
        sb.parent = parent;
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

    // TODO: Make sure that the split block's mutex is not locked at this point. There's no quick 
    //       assertion we can do here. If it's a problem then we can just lock the mutex before 
    //       cleaning it up to make sure noone else can access it?
    m_FreeList.Push(id);

    m_Lock.unlock();
}
