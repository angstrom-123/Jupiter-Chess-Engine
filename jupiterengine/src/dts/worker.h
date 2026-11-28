#pragma once

#include "dts/splitBlock.h"
#include "history.h"
#include "dts/messageQueue.h"
#include "types.h"
#include "treeState.h"

// Worker passes itself to the search call it makes?
// Becuase IT must call search!
class Worker {
public:
    Worker(class DTSManager& manager, SplitBlockManager& sbm, ThreadId id);

    // Entry point for this worker, manager will call this upon thread spawn
    static void EntryPoint(class DTSManager& manager, SplitBlockManager& sbm, ThreadId id);

private:
    void HandleMessage(const Message& message);
    void CopyOutTreeState(TreeState *result);
    void Go(uint64_t msLeft);
    bool SearchLeftmost(uint16_t depth, uint16_t ply);
    void CreateSplitPoint(uint16_t ply);
    int32_t Quiesce(AlphaBeta window, uint16_t ply);

private:
    DTSManager& m_Manager;
    SplitBlockManager& m_Sbm;
    ThreadId m_Id;

    bool m_SearchAborted{false};
    bool m_SearchAbortedByManager{false};
    SplitBlockId m_CurrentSplitBlock{SPLIT_BLOCK_INVALID};

    History m_History{};
    HistoryTable m_HistoryTable{}; // TODO: actually implement this
    KillerMoveBuffer m_Killers{}; // TODO: actually implement this
    AttackTable m_AttackTable{};
    Evaluator m_Eval{m_AttackTable};
    BoardState m_State{};
    PieceSquareTables m_PieceSquareTables{};
    Zobrist m_Zobrist{};
    Buffer<TreeNode, MAX_PLY> m_Nodes;
};
