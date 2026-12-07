#include "worker.h"
#include "manager.h"
#include "util/instrumenter.h"
#include "util/pause.h"
#include <atomic>

void Worker::EntryPoint(const BoardState& state, SharedData& sharedData, SplitBlockManager& sbm, ThreadId id)
{
    JUPITER_TRACE();

    Worker w(state, sharedData, sbm, id);

    while (1) {
        Message message = sharedData.workerQueues[id]->TryDequeue();

        // If a message starts a long search, other messages are ignored until 
        // it is done. In that case, comms should be passed via shared worker 
        // flags and global termination flags.
        w.HandleMessage(message);

        if (sharedData.stopRequested.load(std::memory_order_acquire))
            break;
    }
}

Worker::Worker(const BoardState& state, SharedData& sharedData, SplitBlockManager& sbm, ThreadId id)
    : m_SharedData{sharedData}, m_Sbm{sbm}, m_Id{id}, m_State{state}
{
    JUPITER_TRACE();

    // Initialise our board, the manager gives us a minimal board state that 
    // doesn't include zobrist hashes or pst scores so we compute them here.
    m_State.pstScore = m_PieceSquareTables.ComputeScore(m_State.pieces);
    m_State.zobristKey = m_Zobrist.ComputeKey(m_State);
    m_State.pawnKey = m_Zobrist.ComputePawnKey(m_State);
}

void Worker::HandleMessage(const Message& message)
{
    JUPITER_TRACE();

    // TODO: Currently mid-implementation of the below, I already have some bit 
    //       flags set up per thread (currently just HELP), but not used
    // TODO: Is this efficient? 
    //  - Once the search has begun, maybe we don't handle messages anymore
    //  - Instead, commands like help set flags on the worker which are checked 
    //    at every node or every few nodes.
    //  - This should work for HELP by setting some pointer to the help block to 
    //    copy into that is otherwise nullptr.
    //  - Select is already done by the workers so no need to worry
    //  - Share can be handled at the split block level
    //      - TODO: workers should not lock the split block while searching
    //      - Better to copy it in completely and then only lock it to send in 
    //        the partial search result after completely searching a move 
    //      - then once copied in, set a flag for all the other processors to  
    //        read it and update their a/b bounds 
    //  - Merge is basically a special case of share with a check for if we 
    //    should clean up the block.
    //  - Unsplit is also a special case of share that is done by the last 
    //    processor.
    //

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
        case Command::SEARCH_SB:
            m_SplitBlock = message.splitBlock;
            SplitBlock *sb = m_Sbm.Acquire(m_SplitBlock);

            std::memcpy(&m_State, &sb->state, sizeof(BoardState));
            std::memcpy(&m_History, &sb->history, sizeof(History));
            m_SplitData.window = sb->splitPoint.window;
            m_SplitData.bestScore = sb->splitPoint.score;
            m_SplitData.ply = sb->ply;

            m_Sbm.Release(m_SplitBlock);
            sb = nullptr;

            SearchSplitBlock();
            break;
    }
}

void Worker::SearchSplitBlock()
{
    // Read off moves from the split block, searching legal ones, until exhausted
    while (1) {
        Move move = m_Sbm.SelectMove(m_SplitBlock, m_State, m_Eval, m_HistoryTable);

        // No more moves at our split block, need to join another
        if (!move.IsValid()) {
            SplitPointExhausted();
            return;
        }

        // Skip this move if illegal
        MoveData moveData = m_State.MakeMove(m_Zobrist, m_PieceSquareTables, move);
        if (!m_State.WasLegalMove(m_AttackTable, moveData)) {
            m_State.UnmakeMove(moveData);
            continue;
        }

        int32_t score = 0;

        m_History.Push(m_State.zobristKey);
        if (!m_History.IsRepetition()) {
            uint16_t depth = 2; // TODO
            score = -Search(-m_SplitData.window, depth, m_SplitData.ply);
        }
        m_History.Pop();
        m_State.UnmakeMove(moveData);

        // Search was terminated (by some timeout) so we must clean up
        if (m_SearchAbortedByManager || m_SearchAborted) {
            // TODO: Do we have any cleanup to do here?
            return;
        }

        // Got a new best score (we think) so update our SB and tell helpers to update their windows
        if (score > m_SplitData.bestScore) {
            m_SplitData.bestScore = score;
            m_SplitData.window.alpha = score;

            SplitBlock *sb = m_Sbm.Acquire(m_SplitBlock);

            // Another thread might have written to the split point without us seeing a notification
            // yet so we double-check that our score is actually the best one still.
            if (m_SplitData.bestScore > sb->splitPoint.score) {
                sb->splitPoint.score = m_SplitData.bestScore;
                sb->splitPoint.window = m_SplitData.window;

                // If working together at this split point, notify other workers that they should pull 
                // in the new a/b by setting their SHARE flag. They will also check for beta cutoffs.
                uint64_t otherWorkerBits = sb->workerBits.load(std::memory_order_acquire) & ~(1ull << m_Id);
                while (otherWorkerBits > 0) {
                    ThreadId helper = std::countr_zero(otherWorkerBits);
                    m_SharedData.workerFlags[helper].bits.fetch_or(WorkerFlag::SHARE, std::memory_order_acq_rel);
                    otherWorkerBits &= (otherWorkerBits - 1);
                } 
            }

            m_Sbm.Release(m_SplitBlock);
            sb = nullptr;
        }

        // Beta cutoff at our split point, need to join another
        if (m_SplitData.window.IsBetaCutoff()) {
            SplitPointExhausted();
            return;
        }
    }
}

void Worker::SplitPointExhausted()
{
    // TODO: All of this crap now.
    //          - Will probably need to implement UNSPLIT and MERGE for this to work
}

void Worker::Help()
{
    JUPITER_TRACE();

    TreeState& result = m_SharedData.workerTrees[m_Id];
    std::memcpy(m_Nodes.Data(), result.nodes, sizeof(TreeNode) * m_Nodes.Size());
    result.count = m_Nodes.Size();
}

void Worker::Share(AlphaBeta& window, uint16_t ply)
{
    // TODO: Once this is done, go back to the SearchSplitBlock function and find out what 
    //       happens when we get a beta cutoff.
    //       - Then also do the stuff for the cleanup after that (related to cutoff)
    //

    // Read in the new best score and a/b window from the split block
    SplitBlock *sb = m_Sbm.Acquire(m_SplitBlock);

    m_SplitData.bestScore = sb->splitPoint.score;
    m_SplitData.window = sb->splitPoint.window;

    m_Sbm.Release(m_SplitBlock);
    sb = nullptr;

    // Update the a/b window of the current node we are working on.
    if ((ply - m_SplitData.ply) & 1) {
        // Odd ply distance, update beta
        window.beta = std::min(window.beta, m_SplitData.window.beta);
    } else {
        // Even ply distance, update alpha
        window.alpha = std::max(window.alpha, m_SplitData.window.alpha);
    }
}

void Worker::Go(uint64_t msLeft)
{
    JUPITER_TRACE();

    // TODO: Iterative deepening including msLeft.
    //       Maybe TT hits will make it fine to repeat this
    uint16_t depth = 5;

    // Kick off the search. 
    // This processor goes down the leftmost branch to ply N and updates the alpha/beta bounds down 
    // there. Then it allocates a split block and copies in the split point (at ply N or N-1).
    SearchLeftmost(depth, 0);

    // Start all workers at this split point (including us)
    for (ThreadId i = 0; i < DTS_MAX_THREADS; i++) {
        Message message {
            .command = Command::SEARCH_SB,
            .sentBy = m_Id,
            .splitBlock = m_SplitBlock,
        };
        m_SharedData.workerQueues[i]->Enqueue(message);
    }

    // When we are done searching, set the search as complete in the manager and make sure its best 
    // move is updated accordingly.
}

// Search the first move of each state until ply N, then do a quiescence search and update the 
// bounds at ply N. Then do an initial split to copy out this state and search the rest of the moves 
// at ply N in parallel. If there was a beta cutoff then we do that instead at ply N-1 since ply N 
// doesn't require any more search.
// NOTE: Not checking if we timed out here as this should run extremely fast.
bool Worker::SearchLeftmost(uint16_t depth, uint16_t ply)
{
    JUPITER_TRACE();

    m_NodesSearched++;

    m_Nodes.PushBack(TreeNode());
    TreeNode& node = m_Nodes[ply];

    if (depth == 0) {
        // Once depth is reached, update alpha for only this node
        node.score = Quiesce(node.window, ply);
        node.window.alpha = std::max(node.window.alpha, node.score);

        if (node.window.IsBetaCutoff()) {
            // On a beta cutoff we should split one ply higher so we return true to signal that.
            // This is because a beta cutoff means we shouldn't search this branch further.
            return true;
        } else {
            m_SplitBlock = m_Sbm.AllocateSplitBlock(m_Id, SPLIT_BLOCK_ID_MAX, ply, &m_State, &m_History, &m_Nodes[ply]);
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
                // Not raising alpha since the lower node had a beta cutoff

                // Since there was a beta cutoff we will stop searching that branch and can pop it 
                // off our stack. The rest of the nodes stay on as we have not yet explored their 
                // entire move lists.
                m_Nodes.PopBack();
                m_SplitBlock = m_Sbm.AllocateSplitBlock(m_Id, SPLIT_BLOCK_ID_MAX, ply, &m_State, &m_History, &node);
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

    m_NodesSearched++;
    m_NodesQuiesced++;

    // Termination conditions
    {
        if ((m_NodesSearched & 4095) == 0) {
            if (m_SharedData.stopRequested.load(std::memory_order_acquire)) {
                m_SearchAbortedByManager = true;
                return 0;
            }

            // TODO: Add time bound check here
        }
    }

    // TODO: Flags checks

    // Standing Pat (lower bound on score) is only an option when not in check
    bool inCheck = m_State.KingUnderAttack(m_AttackTable);
    int32_t bestScore = (inCheck) ? -INFINITY_EVAL : m_Eval.Evaluate(m_State);

    window.alpha = std::max(window.alpha, bestScore);
    if (window.IsBetaCutoff())
        return bestScore;

    // Initialise
    MoveStream movegen;
    movegen.Init(m_State, m_AttackTable, m_Killers[std::min(ply, MAX_PLY)], !inCheck);
    bool canMove = false;

    // Search each move (include quiets if we are in check)
    {
        Move move;
        while ((move = movegen.Stream(m_State, m_Eval, m_HistoryTable)).IsValid()) {
            int32_t score = 0;

            // Delta pruning
            {
                if (!inCheck && !Piece::IsValid(move.promote)) {
                    const int32_t DELTA_MARGIN = Piece::Evaluate(Piece::KNIGHT);
                    Piece::Value capture = m_State.pieces.PieceInSquare(Color::Opposite(m_State.turn), move.to);
                    if (!Piece::IsValid(capture)) // en passant
                        capture = Piece::PAWN;

                    // If the capture doesn't raise alpha then skip the move
                    if (bestScore + Piece::Evaluate(capture) + DELTA_MARGIN < window.alpha)
                        continue;
                }
            }

            // Search move (if legal)
            MoveData moveData = m_State.MakeMove(m_Zobrist, m_PieceSquareTables, move);
            if (!m_State.WasLegalMove(m_AttackTable, moveData)) {
                m_State.UnmakeMove(moveData);
                continue;
            }

            m_History.Push(m_State.zobristKey);

            canMove = true;
            if (!m_History.IsRepetition())
                score = -Quiesce(-window, ply + 1);

            m_History.Pop();
            m_State.UnmakeMove(moveData);

            // Manager might have aborted our search
            if (m_SearchAbortedByManager || m_SearchAborted)
                return 0; // Irrelevant value - discarded by caller

            if (score > bestScore) {
                bestScore = score;
                window.alpha = std::max(window.alpha, score);
            }

            if (window.IsBetaCutoff())
                break;
        }
    }

    // Checkmate or stalemate
    if (!canMove)
        bestScore = (inCheck) ? -MATE_EVAL + ply : 0;

    return bestScore;
}

int32_t Worker::Search(AlphaBeta window, uint16_t depth, uint16_t ply)
{
    m_NodesSearched++;

    // Termination conditions
    {
        if (depth == 0) {
            return Quiesce(window, ply);
        }

        // These checks are a little expensive, so I throttle them
        if ((m_NodesSearched & 4095) == 0) {
            if (m_SharedData.stopRequested.load(std::memory_order_acquire)) {
                m_SearchAbortedByManager = true;
                return 0;
            }

            // TODO: Base case for reaching soft / hard time bound
        }
    }

    // Handle flags
    {
        uint32_t flags = m_SharedData.workerFlags[m_Id].bits.load(std::memory_order_acquire);
        uint32_t handledFlags = 0;
        if (flags != WorkerFlag::NONE) {
            // This check is throttled to make sure we don't get overwhelmed and stall
            if ((flags & WorkerFlag::HELP) && (m_NodesSearched & 31) == 0) {
                Help();
                handledFlags |= WorkerFlag::HELP;
            }

            // This is not throttled as it updated our window which we want ASAP
            if (flags & WorkerFlag::SHARE) {
                Share(window, ply); // Updates our window
                handledFlags |= WorkerFlag::SHARE;
            }


            // TODO: Add other flag handling here
        }
        // Unset all the flags we just handled.
        // Flag changes during this processing will be handled on the next iteration 
        m_SharedData.workerFlags[m_Id].bits.fetch_and(~handledFlags, std::memory_order_acq_rel);
    }

    // Need to do a beta cutoff check since our window may have been updated
    if (window.IsBetaCutoff())
        return window.alpha;

    // Initialise 
    int32_t startAlpha = window.alpha;
    int32_t bestScore = -INFINITY_EVAL;
    Move bestMove = Move::Invalid();
    MoveStream movegen;
    movegen.Init(m_State, m_AttackTable, m_Killers[std::min(ply, MAX_PLY)], false);

    // Probe transposition table
    {
        TranspositionTableEntry entry = m_SharedData.transpositionTable.Probe(m_State.zobristKey);
        if (entry.IsValid() && entry.depth >= depth && m_State.IsPseudoLegal(movegen.GetAttacks(), movegen.GetQuiets(), entry.bestMove)) {
            // Check legality of cache move
            MoveData moveData = m_State.MakeMove(m_Zobrist, m_PieceSquareTables, entry.bestMove);
            if (m_State.WasLegalMove(m_AttackTable, moveData)) {
                m_NodesLookedUp++;
                movegen.SetTTMove(entry.bestMove);
                int32_t score = TranspositionTable::DenormalizeScore(entry.score, ply);

                // Early exit if we found an exact match
                if (entry.cutoff == Cutoff::NONE) {
                    m_State.UnmakeMove(moveData);
                    return score;
                }

                // Early exit if we got a beta cutoff
                window.Update(entry.cutoff, score);
                if (window.IsBetaCutoff()) {
                    m_State.UnmakeMove(moveData);
                    return window.alpha; 
                }
            }
            m_State.UnmakeMove(moveData);
        }
    }

    // Search each move
    {
        Move move;
        while ((move = movegen.Stream(m_State, m_Eval, m_HistoryTable)).IsValid()) {
            int32_t score = 0;

            // Search move (if legal)
            MoveData moveData = m_State.MakeMove(m_Zobrist, m_PieceSquareTables, move);
            if (!m_State.WasLegalMove(m_AttackTable, moveData)) {
                m_State.UnmakeMove(moveData);
                continue;
            }

            // Prefetch transposition table entry into the caches
            Prefetch(m_SharedData.transpositionTable.ProbeDirect(m_State.zobristKey));

            m_History.Push(m_State.zobristKey);

            if (!m_History.IsRepetition())
                score = -Search(-window, depth - 1, ply + 1); // TODO: Search extensions

            m_History.Pop();
            m_State.UnmakeMove(moveData);

            // Manager might have aborted our search
            if (m_SearchAbortedByManager || m_SearchAborted)
                return 0; // Irrelevant value - discarded by caller

            if (score > bestScore) {
                bestScore = score;
                bestMove = move;
                window.alpha = std::max(window.alpha, score);
            }

            if (window.IsBetaCutoff()) {
                // TODO: History and killers
                break;
            }
        }
    }

    // Checkmate or stalemate, not stored in TT
    if (!bestMove.IsValid())
        return m_State.KingUnderAttack(m_AttackTable) ? -MATE_EVAL + ply : 0;

    // Save to transposition table
    m_SharedData.transpositionTable.Store(TranspositionTableEntry {
        .hash = m_State.zobristKey, 
        .score = TranspositionTable::NormalizeScore(bestScore, ply),
        .bestMove = bestMove,
        .halfMove = m_State.halfMove,
        .depth = static_cast<uint8_t>(depth),
        .cutoff = TranspositionTable::ClassifyCutoff(bestScore, startAlpha, window.beta)
    });

    return bestScore;
}
