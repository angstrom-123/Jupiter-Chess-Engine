#pragma once 

#include "datastructure/buffer.h"
#include "dts/messageQueue.h"
#include "dts/splitBlock.h"
#include "dts/treeState.h"
#include "dts/types.h"
#include "dts/worker.h"
#include <atomic>
#include <condition_variable>
#include <thread>

struct SharedData {
    // Shared control data
    bool searchDone{false};
    std::mutex searchDoneMutex{};
    std::condition_variable searchDoneCondition{};
    std::atomic<bool> stopRequested{false};
    std::atomic<uint32_t> bestMove{0};  

    // Shared resources
    TranspositionTable transpositionTable{};

    // Shared comms structures
    Buffer<WorkerFlags, DTS_MAX_THREADS> workerFlags;
    Buffer<MessageQueue *, DTS_MAX_THREADS> workerQueues;
    Buffer<TreeState, DTS_MAX_THREADS> workerTrees;
};

class DTSManager {
public:
    DTSManager(const char *fen);
    ~DTSManager();

    // External API
    Move FindBest(uint64_t msLeft);
    void TelemetryJSON(std::string& result) const;
    void MetricsJSON(std::string& result) const;

    // Inter-thread communication
    // INLINE TreeState *WorkerGetTreeStateBlock(ThreadId thread) { return &m_TreeStates[thread]; }
    // INLINE Message WorkerReadMessage(ThreadId thread) { return m_Queues[thread]->TryDequeue(); }
    // INLINE uint32_t WorkerReadFlags(ThreadId thread) { return m_WorkerFlags[thread].bits.load(std::memory_order_acquire); }
    // INLINE void WorkerSetFlags(ThreadId thread, uint32_t flags) { m_WorkerFlags[thread].bits.store(flags, std::memory_order_release); }
    // INLINE void WorkerUnsetFlag(ThreadId thread, WorkerFlag::Value flag) { m_WorkerFlags[thread].bits.fetch_and(~flag, std::memory_order_acq_rel); }
    // INLINE void WorkerSetFlag(ThreadId thread, WorkerFlag::Value flag) { m_WorkerFlags[thread].bits.fetch_or(flag, std::memory_order_release); }
    // INLINE bool WorkerIsStopRequested() { return m_StopRequested.load(std::memory_order_acquire); }
    //
    // void WorkerSendHelpCommand(ThreadId thread);
    //
    // void WorkerSetSearchComplete();
    // void WorkerLaunchSearch(SplitBlockId sb);
    // void WorkerUpdateBestMove(Move move);

public:
    // For initialising threads and interfacing with the board
    BoardState state{};
    float tcSeconds{0};
    float tcIncrement{0};
    EvaluatorConstants weights{EvaluatorConstants::Tuned()};

private:
    // The search done boolean is set to true by the workers if they have finished processing. That 
    // is protected by this mutex. The main thread waits on this condition variable until either the 
    // search is done or the maximum search time is reached. In case of timeout (where search done 
    // is false), a boolean flag is set telling all workers to terminate.

    SplitBlockManager m_SplitBlockManager{};

    Buffer<std::thread, DTS_MAX_THREADS> m_Threads;
    SharedData m_SharedState;                      // All data that threads can access
    uint8_t *m_Arena{nullptr};                      // Memory arena for thread structures
};
