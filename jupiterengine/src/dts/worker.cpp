#include "worker.h"
#include "manager.h"
#include "util/instrumenter.h"
#include "util/pause.h"

void Worker::EntryPoint(DTSManager& manager, SplitBlockManager& sbm, ThreadId id)
{
    JUPITER_TRACE();

    Worker w(manager, sbm, id);

    while (1) {
        Message message = manager.WorkerReadMessage(id);

        w.HandleMessage(message);

        if (manager.WorkerShouldStop(id))
            break;
    }
}

Worker::Worker(DTSManager& manager, SplitBlockManager& sbm, ThreadId id)
    : m_Manager{manager}, m_Sbm{sbm}, m_Id{id} 
{
    JUPITER_TRACE();

    // Initialise our board, the manager gives us a minimal board state that 
    // doesn't include zobrist hashes or pst scores so we compute them here.
    m_State = manager.state;
    m_State.pstScore = m_PieceSquareTables.ComputeScore(m_State.pieces);
    m_State.zobristKey = m_Zobrist.ComputeKey(m_State);
    m_State.pawnKey = m_Zobrist.ComputePawnKey(m_State);
}

void Worker::HandleMessage(const Message& message)
{
    JUPITER_TRACE();

    switch (message.command) {
        case Command::NONE:
            CpuPause();
            break;
        case Command::TUNE:
            m_Eval.SetWeights(*message.weights);
            break;
        case Command::GO:
            Go(message.msLeft);
            break;
        case Command::WORKER_HELP:
            CopyOutTreeState(m_Manager.WorkerGetTreeStateBlock(m_Id));
            break;
    }
}

void Worker::CopyOutTreeState(TreeState *result)
{
    JUPITER_TRACE();

    std::memcpy(m_Nodes.Data(), result->nodes, sizeof(TreeNode) * m_Nodes.Size());
    result->count = m_Nodes.Size();
}

void Worker::Go(uint64_t msLeft)
{
    JUPITER_TRACE();

    // TODO: Iterative deepening including msLeft
    uint16_t depth = 5;

    // Kick off the search. 
    // This processor goes down the leftmost branch to ply N and updates the alpha/beta bounds down 
    // there. Then it allocates a split block and copies in the split point (at ply N or N-1).
    SearchLeftmost(depth, 0);

    // Parallelise.
    // Now we have a live split block for other processors to join so we can tell the manager to 
    // launch them.
    // TODO

    // TODO: This is just for testing, need to actually update the best move in search
    m_Manager.WorkerUpdateBestMove(Move(56, 48, Piece::PAWN));

    if (!m_SearchAbortedByManager)
        m_Manager.WorkerSetSearchComplete();
}

// Search the first move of each state until ply N, then do a quiescence search and update the 
// bounds at ply N. Then do an initial split to copy out this state and search the rest of the moves 
// at ply N in parallel. If there was a beta cutoff then we do that instead at ply N-1 since ply N 
// doesn't require any more search.
bool Worker::SearchLeftmost(uint16_t depth, uint16_t ply)
{
    JUPITER_TRACE();

    m_Nodes.PushBack(TreeNode());
    TreeNode& node = m_Nodes[ply];

    // TODO: Should I throttle this check?
    if (m_Manager.WorkerShouldStop(m_Id)) {
        m_SearchAbortedByManager = true;
        return false;
    }

    // TODO: Add in the time checks once I do iterative deepening. Use the m_SearchAborted flag for 
    //       that, NOT the m_SearchAbortedByManager flag so the manager is cleanly notified that we 
    //       finished our search before the allotted time ran out.

    if (depth == 0) {
        // Once depth is reached, update alpha for only this node
        node.score = Quiesce(node.window, ply);
        node.window.alpha = std::max(node.window.alpha, node.score);

        if (node.window.IsBetaCutoff()) {
            // On a beta cutoff we should split one ply higher so we return true to signal that.
            // This is because a beta cutoff means we shouldn't search this branch further.
            return true;
        } else {
            m_CurrentSplitBlock = m_Sbm.AllocateSplitBlock(m_Id, SPLIT_BLOCK_INVALID, &m_History, &m_Nodes[ply]);
            return false;
        }
    }

    node.moves.Init(m_State, m_AttackTable, m_Killers[std::min(ply, MAX_PLY)], false);

    Move leftmost = Move::Invalid();
    while ((leftmost = node.moves.Stream(m_State, m_Eval, m_HistoryTable)).IsValid()) {
        MoveData moveData = m_State.MakeMove(m_Zobrist, m_PieceSquareTables, leftmost);
        if (m_State.WasLegalMove(m_AttackTable, moveData)) {
            m_History.Push(m_State.zobristKey);

            bool splitNow = SearchLeftmost(depth - 1, ply + 1);

            m_State.UnmakeMove(moveData);
            m_History.Pop();

            // If the recursive call returned true then that means we should split at this ply 
            // because that call reached the base case and found a beta cutoff. Normally, the split 
            // will happen in the base case but in this case we must split one ply higher. This is 
            // done here so that history stays clean.
            if (splitNow) {
                const TreeNode& prevNode = m_Nodes[ply + 1];
                node.score = -prevNode.score;
                // Not raising alpha since the lower node had a beta cutoff (not possible)

                // Since there was a beta cutoff we will stop searching that branch and can pop it 
                // off our stack. The rest of the nodes stay on as we have not yet explored their 
                // entire move lists.
                m_Nodes.PopBack();
                m_CurrentSplitBlock = m_Sbm.AllocateSplitBlock(m_Id, SPLIT_BLOCK_INVALID, &m_History, &node);
            }

            // Only search the leftmost so break after first legal move
            break;
        }
        m_State.UnmakeMove(moveData);
    }

    return false;
}

int32_t Worker::Quiesce(AlphaBeta window, uint16_t ply)
{
    JUPITER_TRACE();

    // TODO: Should I throttle this check?
    if (m_Manager.WorkerShouldStop(m_Id)) {
        m_SearchAbortedByManager = true;
        return 0;
    }

    // TODO: Add in the time checks once I do iterative deepening. Use the m_SearchAborted flag for 
    //       that, NOT the m_SearchAbortedByManager flag so the manager is cleanly notified that we 
    //       finished our search before the allotted time ran out.

    // Standing Pat (lower bound on score) is only an option when not in check
    bool inCheck = m_State.KingUnderAttack(m_AttackTable);
    int32_t bestScore = (inCheck) ? -INFINITY_EVAL : m_Eval.Evaluate(m_State);

    window.alpha = std::max(window.alpha, bestScore);
    if (window.IsBetaCutoff())
        return bestScore;

    Move bestMove = Move::Invalid();

    // Quiescence mode, quiet moves only considered when in check
    MoveStream movegen;
    movegen.Init(m_State, m_AttackTable, m_Killers[std::min(ply, MAX_PLY)], !inCheck);

    Move move;
    while ((move = movegen.Stream(m_State, m_Eval, m_HistoryTable)).IsValid()) {
        // Delta pruning (only non-promotions when not in check)
        if (!inCheck && !Piece::IsValid(move.promote)) {
            const int32_t DELTA_MARGIN = Piece::Evaluate(Piece::KNIGHT); // TODO: This should be tunable?
            Piece::Value capture = m_State.pieces.PieceInSquare(Color::Opposite(m_State.turn), move.to);
            if (!Piece::IsValid(capture)) // en passant
                capture = Piece::PAWN;

            // If the capture doesn't raise alpha then skip the move
            if (bestScore + Piece::Evaluate(capture) + DELTA_MARGIN < window.alpha)
                continue;
        }

        int32_t score = 0;

        // Search move (if legal)
        MoveData moveData = m_State.MakeMove(m_Zobrist, m_PieceSquareTables, move);
        if (m_State.WasLegalMove(m_AttackTable, moveData)) {
            m_History.Push(m_State.zobristKey);

            if (!m_History.IsRepetition())
                score = -Quiesce(-window, ply + 1);

            m_History.Pop();
            m_State.UnmakeMove(moveData);

            // Return a dummy value, discarded at call site
            if (m_SearchAborted)
                return 0;

            // Update search terms
            if (score > bestScore) {
                bestMove = move;
                bestScore = score;
                window.alpha = std::max(window.alpha, score);
            }
            if (window.IsBetaCutoff())
                break;
        } else {
            m_State.UnmakeMove(moveData);
        }
    }

    // Could be in checkmate
    if (inCheck && !bestMove.IsValid())
        bestScore = -MATE_EVAL + ply;

    return bestScore;
}
