#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

#include "libjupiter/board.h"
#include "core.h"
#include "util/exception.h"
#include "util/instrumenter.h"
#include "movegen/move.h"
#include "zobrist.h"

namespace libjupiter {
    void Board::MakeMove(LongAlgebraicMove lan)
    {
        JUPITER_TRACE();

        Move move = Move::FromLAN(lan, m_DTSManager->state.pieces);
        if (!move.IsValid())
            throw JupiterException(std::string("Malformed LAN string: '") + lan.chars + "'");

        m_DTSManager->state.MakeMoveNoIncremental(move);
    }

    void Board::Show(std::string& result) const
    {
        JUPITER_TRACE();

        std::ostringstream ss;
        ss << (m_DTSManager->state.turn == Color::BLACK ? "Black" : "White") << " to move" << std::endl
            << "Castling rights: " << std::endl
            << "    White long: " << ((m_DTSManager->state.rights & CastlingRight::QUEENSIDE_WHITE) ? "true" : "false")
            << ", short: " << ((m_DTSManager->state.rights & CastlingRight::KINGSIDE_WHITE) ? "true" : "false") << std::endl
            << "    Black long: " << ((m_DTSManager->state.rights & CastlingRight::QUEENSIDE_BLACK) ? "true" : "false")
            << ", short: " << ((m_DTSManager->state.rights & CastlingRight::KINGSIDE_BLACK) ? "true" : "false") << std::endl
            << "Board: ";

        const char symbols[Color::MAX_ENUM][Piece::MAX_ENUM] = {
            { 'P', 'N', 'B', 'R', 'Q', 'K' },
            { 'p', 'n', 'b', 'r', 'q', 'k' }
        };

        for (uint64_t i = 0; i < 64; i++) {
            if (i % 8 == 0)
                ss << std::endl << "    ";
            
            const auto [color, piece] = m_DTSManager->state.pieces.PieceInSquare(i);
            if (Color::IsValid(color) && Piece::IsValid(piece))
                ss << symbols[color][piece] << ' ';
            else
                ss << ". ";
        }
        result = ss.str();
    }
}
