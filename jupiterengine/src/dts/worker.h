#pragma once

#include "evaluation/evaluator.h"
#include "splitBlock.h"
#include "history.h"
#include "messageQueue.h"
#include "types.h"
#include "treeState.h"
#include <atomic>

struct WorkerFlag {
    typedef enum : uint32_t {
        NONE = 0x0,     
        HELP = 0x1,     // Stop and copy out tree state to help block
        SHARE = 0x2,    // Pull in the updated a/b bounds at a split point

        // TODO: Add other flags in here
    } Value;
};
// Made this a struct so that I can align it however I want regardless of flag bits. This is to 
// prevent false sharing between threads.
struct alignas(64) WorkerFlags {
    std::atomic<uint32_t> bits{WorkerFlag::NONE};
};

struct SplitPointData {
    AlphaBeta window{};
    int32_t bestScore{-INFINITY_EVAL};
    uint16_t ply{0};
};

class Worker {
public:
    Worker(const BoardState& state, struct SharedData& sharedData, SplitBlockManager& sbm, ThreadId id);

    // Entry point for this worker, manager will call this when creating a new thread
    static void EntryPoint(const BoardState& state, SharedData& sharedData, SplitBlockManager& sbm, ThreadId id);

private:
    void HandleMessage(const Message& message);
    void SearchSplitBlock();
    void Help();
    void Share(AlphaBeta& window, uint16_t ply);
    void SplitPointExhausted();
    void Go(uint64_t msLeft);
    bool SearchLeftmost(uint16_t depth, uint16_t ply);
    int32_t Quiesce(AlphaBeta window, uint16_t ply);
    int32_t Search(AlphaBeta window, uint16_t depth, uint16_t ply);
    
private:
    SharedData& m_SharedData;
    SplitBlockManager& m_Sbm;
    ThreadId m_Id;

    bool m_SearchAborted{false};
    bool m_SearchAbortedByManager{false};

    uint64_t m_NodesSearched{0};
    uint64_t m_NodesQuiesced{0};
    uint64_t m_NodesLookedUp{0};

    // These are overwritten by the active split block
    BoardState m_State{};
    History m_History{};

    SplitBlockId m_SplitBlock{SPLIT_BLOCK_ID_MAX};
    SplitPointData m_SplitData{}; // Current snapshot of sb values (if working at one)

    // TODO: These are gonna have to go in the split block probably
    HistoryTable m_HistoryTable{}; // TODO: actually implement this

    // NOTE: Implicitly copying out killers to tree state because they are copied into every single 
    // tree node on Init. 
    // TODO: Need to check that this is a legal thing to do, otherwise might 
    // need to start passing them in dynamically like the history table.
    KillerMoveBuffer m_Killers{}; // TODO: actually implement this

    AttackTable m_AttackTable{};
    Evaluator m_Eval{m_AttackTable};
    PieceSquareTables m_PieceSquareTables{};
    Zobrist m_Zobrist{};
    Buffer<TreeNode, MAX_PLY> m_Nodes;
};
