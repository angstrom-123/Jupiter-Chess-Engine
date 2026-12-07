#include "manager.h"
#include "dts/types.h"
#include "util/fenParser.h"
#include "util/instrumenter.h"
#include "worker.h"
#include <atomic>

DTSManager::DTSManager(const char *fen)
{
    JUPITER_TRACE();

    // Load in the fen string
    fen::Parse(fen, nullptr, state);

    // Allocate everything
    constexpr std::size_t queueBytesOffset = 0;
    constexpr std::size_t queueBytesPerThread = sizeof(MessageQueue); // Each struct is already aligned to 64

    constexpr std::size_t nodeBytesOffset = DTS_MAX_THREADS * queueBytesPerThread;
    constexpr std::size_t nodeBytesPerThread = (MAX_PLY * sizeof(TreeNode) / 64) * 64; // Align each allocation to 64

    constexpr std::size_t arenaBytes = (queueBytesPerThread + nodeBytesPerThread) * DTS_MAX_THREADS;
    m_Arena = new uint8_t[arenaBytes]; // 0 initialised

    // Initialise and suballocate each worker's share of shared memory
    for (ThreadId i = 0; i < DTS_MAX_THREADS; i++) {
        m_SharedState.workerQueues.PushBack(reinterpret_cast<MessageQueue *>(&m_Arena[queueBytesOffset + queueBytesPerThread * i]));
        m_SharedState.workerTrees.PushBack(TreeState {
            .nodes = reinterpret_cast<TreeNode *>(&m_Arena[nodeBytesOffset + nodeBytesPerThread * i]),
            .count = 0
        });
        m_SharedState.workerFlags.PushBack({0});
    }
}

DTSManager::~DTSManager()
{
    JUPITER_TRACE();

    delete[] m_Arena;
}

Move DTSManager::FindBest(uint64_t msLeft)
{
    JUPITER_TRACE();

    m_SharedState.searchDone = false;
    m_SharedState.stopRequested.store(false, std::memory_order_relaxed);
    m_SharedState.bestMove.store(0, std::memory_order_relaxed);

    // TODO: OPTIMISATION:
    //       Might be better to have a live threadpool the whole time and just send it commands to 
    //       initialise each thread for each search, rather than spawning new threads each time.
    for (ThreadId i = 0; i < DTS_MAX_THREADS; i++) {
        m_Threads.EmplaceBack([this, i] { Worker::EntryPoint(state, m_SharedState, m_SplitBlockManager, i); });
    }

    // Tell one thread to kick off the dts search, it will bring in the others 
    Message message {
        .command = Command::GO,
        .sentBy = MANAGER_THREAD_ID,
        .msLeft = msLeft
    };
    m_SharedState.workerQueues[0]->Enqueue(message);

    INFO("Manager just enqueued the go command");
    {
        std::unique_lock<std::mutex> lock(m_SharedState.searchDoneMutex);

        // Wait until we finish searching or time out
        m_SharedState.searchDoneCondition.wait_for(lock, std::chrono::milliseconds(msLeft), [this] { return m_SharedState.searchDone; });
    }

    INFO("Manager is out of the wait");

    m_SharedState.stopRequested.store(true, std::memory_order_release);
    for (ThreadId i = 0; i < DTS_MAX_THREADS; i++) {
        m_Threads[i].join();
    }
    m_Threads.Clear();

    INFO("Manager joined all threads");

    // At this point, workers will have told us the best move
    uint32_t bestMove = m_SharedState.bestMove.load(std::memory_order_acquire);
    return (bestMove > 0) ? Move::Unpack(bestMove) : Move::Invalid();
}

void DTSManager::TelemetryJSON(std::string& result) const
{
    JUPITER_TRACE();

    // TODO
    //  depth
    //  nodesSearched
    //  nodesLookedUp
    //  nodesQuiesced
    //  pawnsLookedUp
    //  evaluations
    //  searchTime
    result = "Not implemented: telemetry";
}

void DTSManager::MetricsJSON(std::string& result) const
{
    JUPITER_TRACE();

    // TODO:
    //  ttSize
    //  ptSize
    //  bookMoves
    result = "Not implemented: metrics";
}

// void DTSManager::WorkerSetSearchComplete()
// {
//     JUPITER_TRACE();
//
//     INFO("Worker set the search as complete");
//
//     // Safely set the flag
//     m_SearchDoneMutex.lock();
//     m_SearchDone = true;
//     m_SearchDoneMutex.unlock();
//
//     // Notify the manager that there has been a change
//     m_SearchDoneCondition.notify_one();
// }
//
// void DTSManager::WorkerLaunchSearch(SplitBlockId sb)
// {
//     JUPITER_TRACE();
//
//     // This function is called by worker 0 after they created the first split point. This launches 
//     // all other workers at that split point.
//     for (ThreadId i = 1; i < DTS_MAX_THREADS; i++) {
//         Message message {
//             .command = Command::START_AT,
//             .sentBy = MANAGER_THREAD_ID,
//             .splitBlock = sb
//         };
//         m_Queues[i]->Enqueue(message);
//     }
// }
//
// void DTSManager::WorkerUpdateBestMove(Move move)
// {
//     JUPITER_TRACE();
//
//     m_BestMove.store(move.Pack(), std::memory_order_release);
// }
